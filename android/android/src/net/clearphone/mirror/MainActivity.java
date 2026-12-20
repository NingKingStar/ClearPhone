package net.clearphone.mirror;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.ClipData;
import android.content.ClipboardManager;
import android.content.Context;
import android.content.Intent;
import android.content.res.ColorStateList;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.Paint;
import android.graphics.RectF;
import android.graphics.Typeface;
import android.graphics.drawable.Drawable;
import android.graphics.drawable.GradientDrawable;
import android.graphics.drawable.RippleDrawable;
import android.graphics.drawable.StateListDrawable;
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
import android.view.WindowInsets;
import android.view.WindowManager;
import android.view.inputmethod.EditorInfo;
import android.view.inputmethod.InputMethodManager;
import android.widget.Button;
import android.widget.EditText;
import android.widget.FrameLayout;
import android.widget.GridLayout;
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

    private static final int BG = 0xFFF5F4F0;
    private static final int SURFACE = 0xFFFFFFFF;
    private static final int LIGHT = 0xFFFAF9F6;
    private static final int WARM = 0xFFEBE9E2;
    private static final int INK = 0xFF161614;
    private static final int MUTED = 0xFF52514D;
    private static final int FAINT = 0xFF8A8882;
    private static final int HAIR = 0x1F161614;
    private static final int GRAPHITE = 0xFF1C1C1F;
    private static final int GREEN = 0xFF16A34A;
    private static final int AMBER = 0xFFC27803;
    private static final int RED = 0xFFC81E1E;

    private static final int BUTTON_PRIMARY = 0;
    private static final int BUTTON_SECONDARY = 1;
    private static final int BUTTON_DANGER = 2;
    private static final int BUTTON_AMBER = 3;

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
    private TextView moreLabel;
    private TextView ipView;
    private Button resumeCapture;
    private Button scanButton;
    private LinearLayout nearbyList;
    private TextView nearbyStatus;
    private Button nearbyRefresh;
    private boolean findingNearby;
    private boolean wasSharing;
    private int nearbyGeneration;
    private LanDiscovery.Request nearbyRequest;
    private AlertDialog nearbyDialog;
    private final Runnable nearbyRefreshTask = () -> refreshNearby();
    private Button pasteButton;
    private Button createButton;
    private Button connectButton;
    private Button stopButton;
    private LinearLayout pastePanel;
    private LinearLayout morePanel;
    private EditText pairField;
    private Switch controlSwitch;
    private Switch shareControlSwitch,audioSwitch;
    private MirrorService pendingAudio;
    private final Button[] qualityButtons = new Button[QUALITIES.length];
    private final Button[] frameButtons = new Button[FRAMES.length];

    private boolean preparing;
    private boolean inlineComputer;
    private boolean moreOpen;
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

        FrameLayout shell = new FrameLayout(this);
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
        content.setPadding(dp(20), dp(16), dp(20), dp(36));
        scroll.addView(content, new ScrollView.LayoutParams(-1, -2));
        shell.addView(scroll, new FrameLayout.LayoutParams(-1, -1));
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
        addAfter(header, text("轻投屏", 24, INK, true), 0);
        header.addView(new Space(this), new LinearLayout.LayoutParams(0, 1, 1));
        View led = new View(this);
        led.setBackground(circle(GREEN));
        header.addView(led, new LinearLayout.LayoutParams(dp(7), dp(7)));
        ipView = mono("", 12, MUTED);
        addAfter(header, ipView, 7);
        homeStatus = mono("", 1, MUTED);
        homeStatus.setVisibility(View.GONE);
        add(homeView, header, 0, 0);

        LinearLayout sculpture = new LinearLayout(this);
        sculpture.setOrientation(LinearLayout.HORIZONTAL);
        sculpture.setGravity(Gravity.CENTER_VERTICAL);
        sculpture.setPadding(dp(20), dp(18), dp(18), dp(18));
        GradientDrawable sculptureFill = new GradientDrawable(
                GradientDrawable.Orientation.TL_BR, new int[]{0xFFFFFFFF, 0xFFF1EFE9});
        sculptureFill.setCornerRadius(dp(22));
        sculptureFill.setStroke(dp(1), HAIR);
        sculpture.setBackground(sculptureFill);
        LinearLayout sculptureCopy = new LinearLayout(this);
        sculptureCopy.setOrientation(LinearLayout.VERTICAL);
        sculptureCopy.addView(text("同网直连，无云中转", 16, INK, true), new LinearLayout.LayoutParams(-1, -2));
        TextView sculptureDetail = text("每次共享均由系统确认。\n手机端可随时一键停止。", 12, MUTED, false);
        sculptureDetail.setLineSpacing(dp(2), 1f);
        sculptureCopy.addView(sculptureDetail, new LinearLayout.LayoutParams(-1, -2));
        sculpture.addView(sculptureCopy, new LinearLayout.LayoutParams(0, -2, 1));
        SculptureArtwork sculptureArt = new SculptureArtwork(this);
        sculptureArt.setContentDescription("手机和电脑在同一局域网中连接");
        sculpture.addView(sculptureArt, new LinearLayout.LayoutParams(dp(74), dp(74)));
        add(homeView, sculpture, 13, 0);

        LinearLayout nearby = card(15, SURFACE, HAIR, 18);
        LinearLayout nearbyHeader = new LinearLayout(this);
        nearbyHeader.setGravity(Gravity.CENTER_VERTICAL);
        nearbyHeader.addView(text("附近电脑", 17, INK, true), new LinearLayout.LayoutParams(0,-2,1));
        nearbyRefresh = button("刷新", BUTTON_SECONDARY);
        nearbyRefresh.setOnClickListener(view -> refreshNearby());
        nearbyHeader.addView(nearbyRefresh, new LinearLayout.LayoutParams(dp(64),dp(38)));
        add(nearby, nearbyHeader, 0, 0);
        nearbyStatus = text("正在查找同一 Wi-Fi 下的电脑…", 12, MUTED, false);
        add(nearby, nearbyStatus, 7, 0);
        nearbyList = new LinearLayout(this);
        nearbyList.setOrientation(LinearLayout.VERTICAL);
        add(nearby, nearbyList, 4, 0);
        add(homeView, nearby, 13, 0);

        scanButton = actionButton("扫描电脑二维码", "附近连接不可用时使用",
                BUTTON_SECONDARY, 0);
        scanButton.setOnClickListener(view -> {
            if (!MirrorService.active) startActivityForResult(new Intent(this, PairScanActivity.class), SCAN_PC);
        });
        LinearLayout.LayoutParams scanParams = add(homeView, scanButton, 14, 0);
        scanButton.setGravity(Gravity.CENTER_VERTICAL | Gravity.START);
        scanButton.setPadding(dp(18), dp(10), dp(16), dp(10));
        scanButton.setMinHeight(dp(76));
        scanParams.height = dp(60);
        scanButton.setMinHeight(dp(60));

        LinearLayout paired = new LinearLayout(this);
        paired.setOrientation(LinearLayout.HORIZONTAL);
        pasteButton = actionButton("粘贴电脑配对码", "手动输入 CP03R", BUTTON_SECONDARY, 1);
        pasteButton.setOnClickListener(view -> revealComputerCode());
        pasteButton.setGravity(Gravity.CENTER_VERTICAL | Gravity.START);
        pasteButton.setPadding(dp(14), dp(10), dp(10), dp(10));
        pasteButton.setMinHeight(dp(92));
        addEqual(paired, pasteButton, 0);
        pasteButton.getLayoutParams().height = dp(92);
        createButton = actionButton("生成手机配对码", "让电脑主动连手机", BUTTON_SECONDARY, 2);
        createButton.setOnClickListener(view -> generateAndShare());
        createButton.setGravity(Gravity.CENTER_VERTICAL | Gravity.START);
        createButton.setPadding(dp(14), dp(10), dp(10), dp(10));
        createButton.setMinHeight(dp(92));
        addEqual(paired, createButton, 1);
        createButton.getLayoutParams().height = dp(92);
        add(homeView, paired, 10, 0);

        preparingView = text("", 13, MUTED, false);
        preparingView.setGravity(Gravity.CENTER);
        preparingView.setVisibility(View.GONE);
        add(homeView, preparingView, 8, 0);

        pastePanel = card(15, SURFACE, 0x26161614, 18);
        pastePanel.setVisibility(View.GONE);
        add(homeView, pastePanel, 10, 0);
        add(pastePanel, text("粘贴完整电脑配对码", 15, INK, true), 0, 0);
        add(pastePanel, text("配对码只在本机用于验证电脑，不会上传。", 12, MUTED, false), 5, 0);
        pairField = new EditText(this);
        pairField.setSingleLine(true);
        pairField.setSaveEnabled(false);
        pairField.setInputType(InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_VARIATION_PASSWORD
                | InputType.TYPE_TEXT_FLAG_NO_SUGGESTIONS);
        pairField.setImportantForAutofill(View.IMPORTANT_FOR_AUTOFILL_NO);
        pairField.setImeOptions(EditorInfo.IME_FLAG_NO_PERSONALIZED_LEARNING | EditorInfo.IME_ACTION_DONE);
        pairField.setTextColor(INK);
        pairField.setHintTextColor(FAINT);
        pairField.setTextSize(14);
        pairField.setHint("CP03R 开头的电脑配对码");
        pairField.setBackground(round(LIGHT, 10, HAIR));
        pairField.setPadding(dp(13), dp(10), dp(13), dp(10));
        pairField.setMinHeight(dp(50));
        pairField.setFilters(new InputFilter[]{new InputFilter.LengthFilter(256)});
        add(pastePanel, pairField, 12, 0);
        connectButton = button("验证并连接", BUTTON_PRIMARY);
        connectButton.setOnClickListener(view -> confirmComputerCode());
        add(pastePanel, connectButton, 9, 0);
        pairField.setOnEditorActionListener((view, action, event) -> {
            if (action == EditorInfo.IME_ACTION_DONE) {
                confirmComputerCode();
                return true;
            }
            return false;
        });

        LinearLayout control = card(0, SURFACE, HAIR, 18);
        add(homeView, control, 14, 0);
        LinearLayout controlRow = new LinearLayout(this);
        controlRow.setGravity(Gravity.CENTER_VERTICAL);
        controlRow.setPadding(dp(16), dp(14), dp(16), dp(14));
        LinearLayout controlTitle = new LinearLayout(this);
        controlTitle.setOrientation(LinearLayout.VERTICAL);
        controlTitle.addView(text("共享期间允许电脑控制", 14, INK, true),
                new LinearLayout.LayoutParams(-1, -2));
        TextView controlHint = text("仅画面可见且未锁屏时接收单指触控", 12, FAINT, false);
        controlTitle.addView(controlHint, new LinearLayout.LayoutParams(-1, -2));
        controlRow.addView(controlTitle, new LinearLayout.LayoutParams(0, -2, 1));
        controlSwitch = new Switch(this);
        styleSwitch(controlSwitch);
        controlSwitch.setOnCheckedChangeListener((button, checked) -> {
            if (!syncingControl) {
                MirrorService.setControlPreference(this, checked);
                draw();
            }
        });
        controlRow.addView(controlSwitch);
        control.addView(controlRow, new LinearLayout.LayoutParams(-1, -2));
        View divider = new View(this);
        divider.setBackgroundColor(HAIR);
        control.addView(divider, new LinearLayout.LayoutParams(-1, dp(1)));
        LinearLayout accessRow = new LinearLayout(this);
        accessRow.setGravity(Gravity.CENTER_VERTICAL);
        accessRow.setPadding(dp(16), dp(12), dp(12), dp(12));
        accessibilityView = text("", 12, MUTED, false);
        accessibilityView.setMaxLines(2);
        accessRow.addView(accessibilityView, new LinearLayout.LayoutParams(0, -2, 1));
        Button openAccessibility = button("设置", BUTTON_SECONDARY);
        openAccessibility.setOnClickListener(view ->
                startActivity(new Intent(Settings.ACTION_ACCESSIBILITY_SETTINGS)));
        openAccessibility.setMinHeight(dp(36));
        accessRow.addView(openAccessibility, new LinearLayout.LayoutParams(dp(64), dp(36)));
        control.addView(accessRow, new LinearLayout.LayoutParams(-1, -2));

        LinearLayout moreHeader = new LinearLayout(this);
        moreHeader.setGravity(Gravity.CENTER_VERTICAL);
        moreHeader.setBackground(round(SURFACE, 16, HAIR));
        moreHeader.setPadding(dp(4), dp(8), dp(4), dp(8));
        moreLabel = text("连接诊断与设置", 13, MUTED, true);
        moreHeader.addView(moreLabel, new LinearLayout.LayoutParams(0, -2, 1));
        TextView chevron = text("＋", 18, FAINT, false);
        moreHeader.addView(chevron);
        moreHeader.setOnClickListener(view -> {
            moreOpen = !moreOpen;
            morePanel.setVisibility(moreOpen ? View.VISIBLE : View.GONE);
            moreLabel.setText(moreOpen ? "收起诊断与设置" : "连接诊断与设置");
            chevron.setText(moreOpen ? "－" : "＋");
        });
        add(homeView, moreHeader, 12, 0);

        morePanel = card(16, SURFACE, HAIR, 16);
        morePanel.setVisibility(View.GONE);
        add(homeView, morePanel, 2, 0);
        add(morePanel, text("共享画质", 13, MUTED, true), 0, 0);
        LinearLayout qualities = new LinearLayout(this);
        qualities.setOrientation(LinearLayout.HORIZONTAL);
        for (int i = 0; i < QUALITIES.length; i++) {
            final int index = i;
            Button choice = optionButton(QUALITY_LABELS[i]);
            choice.setOnClickListener(view -> {
                MirrorService.setStreamPreference(this, QUALITIES[index], MirrorService.fpsPreferred(this));
                updateOptionButtons();
            });
            qualityButtons[i] = choice;
            addEqual(qualities, choice, i);
        }
        add(morePanel, qualities, 9, 0);
        add(morePanel, text("编码上限", 13, MUTED, true), 15, 0);
        LinearLayout frames = new LinearLayout(this);
        frames.setOrientation(LinearLayout.HORIZONTAL);
        for (int i = 0; i < FRAMES.length; i++) {
            final int index = i;
            Button choice = optionButton(FRAMES[i] + " fps");
            choice.setOnClickListener(view -> {
                MirrorService.setStreamPreference(this, MirrorService.qualityPreferred(this), FRAMES[index]);
                updateOptionButtons();
            });
            frameButtons[i] = choice;
            addEqual(frames, choice, i);
        }
        add(morePanel, frames, 9, 0);
        add(morePanel, text("连接诊断", 13, MUTED, true), 17, 0);
        diagnosticsView = mono("", 12, MUTED);
        diagnosticsView.setLineSpacing(dp(3), 1f);
        add(morePanel, diagnosticsView, 7, 0);

        stateView = text("", 13, MUTED, false);
        stateView.setLineSpacing(dp(3), 1f);
        stateView.setVisibility(View.GONE);
        add(homeView, stateView, 18, 0);
    }

    private void buildSharing() {
        LinearLayout header = new LinearLayout(this);
        header.setGravity(Gravity.CENTER_VERTICAL);
        addAfter(header, text("轻投屏", 24, INK, true), 0);
        header.addView(new Space(this), new LinearLayout.LayoutParams(0, 1, 1));
        shareStatus = text("● 准备中", 12, MUTED, true);
        header.addView(shareStatus);
        add(shareView, header, 0, 0);

        LinearLayout session = new LinearLayout(this);
        session.setOrientation(LinearLayout.VERTICAL);
        session.setGravity(Gravity.CENTER_HORIZONTAL);
        session.setBackground(round(SURFACE, 22, HAIR));
        session.setPadding(dp(20), dp(25), dp(20), dp(22));
        add(shareView, session, 14, 0);
        ApertureArtwork aperture = new ApertureArtwork(this);
        aperture.setContentDescription("本地屏幕共享");
        session.addView(aperture, new LinearLayout.LayoutParams(dp(64), dp(64)));
        shareTitle = text("正在连接", 18, INK, true);
        shareTitle.setGravity(Gravity.CENTER);
        LinearLayout.LayoutParams titleParams = add(session, shareTitle, 12, 0);
        titleParams.gravity = Gravity.CENTER;
        shareTimer = mono("已持续 00:00:00 · 仅本地局域网", 12, MUTED);
        shareTimer.setGravity(Gravity.CENTER);
        LinearLayout.LayoutParams timerParams = add(session, shareTimer, 6, 0);
        timerParams.gravity = Gravity.CENTER;
        shareState = text("", 12, MUTED, false);
        shareState.setLineSpacing(dp(3), 1f);
        shareState.setGravity(Gravity.CENTER);
        LinearLayout.LayoutParams stateParams = add(session, shareState, 8, 0);
        stateParams.gravity = Gravity.CENTER;
        resumeCapture = button("重新授权屏幕", BUTTON_PRIMARY);
        resumeCapture.setOnClickListener(view -> requestResumeConsent());
        add(session, resumeCapture, 14, 0);

        GridLines grid = new GridLines(this);
        grid.setColumnCount(2);
        grid.setUseDefaultMargins(false);
        grid.setBackground(round(SURFACE, 18, HAIR));
        grid.setPadding(dp(1), dp(1), dp(1), dp(1));
        add(shareView, grid, 14, 0);
        shareQuality = gridCell(grid, 0, 0, "编码画质");
        shareCap = gridCell(grid, 0, 1, "硬件编码上限");
        shareTransport = gridCell(grid, 1, 0, "安全通道");
        shareTls = gridCell(grid, 1, 1, "电脑证书指纹");
        certificate = mono("", 11, FAINT);
        certificate.setVisibility(View.GONE);

        LinearLayout control = card(16, SURFACE, HAIR, 18);
        add(shareView, control, 14, 0);
        LinearLayout controlTitle = new LinearLayout(this);
        controlTitle.setGravity(Gravity.CENTER_VERTICAL);
        controlTitle.addView(text("允许本次电脑单指触控", 14, INK, true),
                new LinearLayout.LayoutParams(0, -2, 1));
        shareControlSwitch = new Switch(this);
        styleSwitch(shareControlSwitch);
        shareControlSwitch.setOnCheckedChangeListener((button, checked) -> {
            if (!syncingControl) {
                MirrorService.setControlPreference(this, checked);
                draw();
            }
        });
        controlTitle.addView(shareControlSwitch);
        add(control, controlTitle, 0, 0);
        audioSwitch = new Switch(this);
        styleSwitch(audioSwitch);
        audioSwitch.setText("允许本次共享媒体声音");
        audioSwitch.setOnCheckedChangeListener((button,checked)->{
            if(syncingControl)return;
            MirrorService sharing=MirrorService.audioSession();
            if(sharing==null)return;
            if(checked&&checkSelfPermission(android.Manifest.permission.RECORD_AUDIO)!=android.content.pm.PackageManager.PERMISSION_GRANTED){
                pendingAudio=sharing;
                requestPermissions(new String[]{android.Manifest.permission.RECORD_AUDIO},701);
            }else sharing.allowAudio(checked);
        });
        add(control,audioSwitch,10,0);
        add(control,text("系统会请求录音权限，仅共享允许采集的媒体和游戏声音，不采集麦克风。在电脑设置中选择电脑播放。",12,FAINT,false),4,0);
        accessibilityShareView = text("", 12, MUTED, false);
        add(control, accessibilityShareView, 5, 0);
        Button openAccessibility = button("打开无障碍设置", BUTTON_SECONDARY);
        openAccessibility.setOnClickListener(view ->
                startActivity(new Intent(Settings.ACTION_ACCESSIBILITY_SETTINGS)));
        add(control, openAccessibility, 12, 0);
        View controlDivider = new View(this);
        controlDivider.setBackgroundColor(HAIR);
        add(control, controlDivider, 12, 0).height = dp(1);
        add(control, text("系统隐私保护生效中。锁屏、指纹验证与受保护密码界面不会投射到电脑端。",
                12, FAINT, false), 10, 0);

        LinearLayout diagnostic = card(16, SURFACE, HAIR, 18);
        add(shareView, diagnostic, 14, 0);
        add(diagnostic, text("连接诊断", 13, MUTED, true), 0, 0);
        shareDiagnostic = mono("", 12, MUTED);
        shareDiagnostic.setLineSpacing(dp(3), 1f);
        add(diagnostic, shareDiagnostic, 7, 0);

        stopButton = button("停止共享（立即作废配对码）", BUTTON_DANGER);
        stopButton.setOnClickListener(view -> {
            MirrorService.stopSharing();
            draw();
        });
        add(shareView, stopButton, 16, 0);
        add(shareView, text("锁定手机会暂停画面与触控。系统保留共享授权时，解锁后自动恢复。系统结束授权后只需重新确认，无需重新输码。",
                12, FAINT, false), 12, 2);
    }

    private TextView gridCell(GridLayout grid, int row, int column, String label) {
        LinearLayout cell = new LinearLayout(this);
        cell.setOrientation(LinearLayout.VERTICAL);
        cell.setPadding(dp(14), dp(13), dp(14), dp(13));
        add(cell, text(label, 11, FAINT, false), 0, 0);
        TextView value = text("—", 14, INK, true);
        value.setMaxLines(2);
        add(cell, value, 4, 0);
        GridLayout.LayoutParams lp = new GridLayout.LayoutParams();
        lp.width = 0;
        lp.height = -2;
        lp.columnSpec = GridLayout.spec(column, 1f);
        lp.rowSpec = GridLayout.spec(row);
        grid.addView(cell, lp);
        return value;
    }

    private static final class BrandMark extends View {
        private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
        BrandMark(Context context) { super(context); }
        @Override protected void onDraw(Canvas canvas) {
            float w = getWidth(), h = getHeight(), s = Math.min(w, h);
            paint.setStyle(Paint.Style.FILL);
            paint.setColor(INK);
            canvas.drawRoundRect(s * .07f, s * .19f, s * .70f, s * .66f, s * .12f, s * .12f, paint);
            paint.setColor(BG);
            canvas.drawRoundRect(s * .15f, s * .27f, s * .62f, s * .58f, s * .055f, s * .055f, paint);
            paint.setColor(INK);
            canvas.drawRoundRect(s * .52f, s * .39f, s * .92f, s * .88f, s * .11f, s * .11f, paint);
            paint.setColor(SURFACE);
            canvas.drawRoundRect(s * .59f, s * .46f, s * .85f, s * .79f, s * .045f, s * .045f, paint);
            paint.setColor(GREEN);
            canvas.drawCircle(s * .72f, s * .83f, s * .025f, paint);
        }
    }

    private static final class HeroArtwork extends View {
        private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
        HeroArtwork(Context context) { super(context); }
        @Override protected void onDraw(Canvas canvas) {
            float w = getWidth(), h = getHeight(), cx = w * .5f, cy = h * .48f;
            paint.setStyle(Paint.Style.FILL);
            paint.setColor(WARM);
            canvas.drawCircle(cx, cy, Math.min(w, h) * .38f, paint);
            paint.setStyle(Paint.Style.STROKE);
            paint.setStrokeWidth(dp(1));
            paint.setColor(0x16161614);
            canvas.drawCircle(cx, cy, Math.min(w, h) * .25f, paint);
            canvas.drawCircle(cx, cy, Math.min(w, h) * .36f, paint);
            paint.setStrokeCap(Paint.Cap.ROUND);
            paint.setStrokeWidth(dp(2));
            paint.setColor(GREEN);
            canvas.drawArc(new RectF(cx - w * .16f, cy - h * .25f, cx + w * .16f, cy + h * .07f),
                    205, 130, false, paint);
            paint.setColor(0x33161614);
            canvas.drawArc(new RectF(cx - w * .23f, cy - h * .37f, cx + w * .23f, cy + h * .13f),
                    208, 124, false, paint);
            paint.setStyle(Paint.Style.FILL);
            paint.setColor(INK);
            float pw = Math.min(w * .19f, dp(92)), ph = Math.min(h * .43f, dp(132));
            canvas.drawRoundRect(cx - pw / 2, cy - ph * .27f, cx + pw / 2, cy + ph * .73f,
                    dp(18), dp(18), paint);
            paint.setColor(0xFF343439);
            canvas.drawRoundRect(cx - pw * .40f, cy - ph * .20f, cx + pw * .40f, cy + ph * .62f,
                    dp(11), dp(11), paint);
            paint.setColor(GREEN);
            canvas.drawCircle(cx + pw * .68f, cy + ph * .45f, dp(5), paint);
            paint.setColor(0x55FFFFFF);
            canvas.drawCircle(cx, cy + ph * .67f, dp(2), paint);
        }
        private float dp(float v) { return v * getResources().getDisplayMetrics().density; }
    }

    private static final class SculptureArtwork extends View {
        private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
        SculptureArtwork(Context context) { super(context); }
        @Override protected void onDraw(Canvas canvas) {
            float w = getWidth(), h = getHeight(), d = getResources().getDisplayMetrics().density;
            paint.setStyle(Paint.Style.FILL);
            paint.setColor(0xEFFFFFFF);
            RectF back = new RectF(w * .10f, h * .18f, w * .76f, h * .65f);
            canvas.drawRoundRect(back, 13 * d, 13 * d, paint);
            paint.setStyle(Paint.Style.STROKE);
            paint.setStrokeWidth(d);
            paint.setColor(0x20161614);
            canvas.drawRoundRect(back, 13 * d, 13 * d, paint);
            paint.setStyle(Paint.Style.FILL);
            paint.setColor(0xEB18181B);
            RectF front = new RectF(w * .55f, h * .34f, w * .94f, h * .90f);
            canvas.drawRoundRect(front, 13 * d, 13 * d, paint);
            paint.setColor(GREEN);
            canvas.drawCircle(w * .745f, h * .82f, 2.6f * d, paint);
        }
    }

    private static final class ApertureArtwork extends View {
        private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
        ApertureArtwork(Context context) { super(context); }
        @Override protected void onDraw(Canvas canvas) {
            float w = getWidth(), h = getHeight(), d = getResources().getDisplayMetrics().density;
            float cx = w / 2, cy = h / 2;
            paint.setStyle(Paint.Style.STROKE);
            paint.setStrokeWidth(d);
            paint.setColor(0x4716A34A);
            canvas.drawCircle(cx, cy, Math.min(w, h) * .44f, paint);
            paint.setStyle(Paint.Style.FILL);
            paint.setColor(LIGHT);
            canvas.drawCircle(cx, cy, Math.min(w, h) * .39f, paint);
            paint.setStyle(Paint.Style.STROKE);
            paint.setColor(HAIR);
            canvas.drawCircle(cx, cy, Math.min(w, h) * .39f, paint);
            paint.setStrokeCap(Paint.Cap.ROUND);
            paint.setStrokeWidth(1.7f * d);
            paint.setColor(INK);
            RectF monitor = new RectF(w * .25f, h * .32f, w * .75f, h * .63f);
            canvas.drawRoundRect(monitor, 3 * d, 3 * d, paint);
            canvas.drawLine(w * .37f, h * .72f, w * .63f, h * .72f, paint);
            canvas.drawLine(cx, h * .63f, cx, h * .72f, paint);
        }
    }

    private static final class GridLines extends GridLayout {
        private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
        GridLines(Context context) {
            super(context);
            setWillNotDraw(false);
            paint.setStyle(Paint.Style.STROKE);
            paint.setStrokeWidth(Math.max(1, getResources().getDisplayMetrics().density));
            paint.setColor(HAIR);
        }
        @Override protected void onDraw(Canvas canvas) {
            super.onDraw(canvas);
            canvas.drawLine(getWidth() / 2f, 0, getWidth() / 2f, getHeight(), paint);
            canvas.drawLine(0, getHeight() / 2f, getWidth(), getHeight() / 2f, paint);
        }
    }

    private static final class GlyphDrawable extends Drawable {
        private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
        private final int kind;
        private final int size;
        private final float density;
        GlyphDrawable(Context context, int kind, int color) {
            this.kind = kind;
            density = context.getResources().getDisplayMetrics().density;
            size = Math.round(20 * density);
            paint.setColor(color);
            paint.setStyle(Paint.Style.STROKE);
            paint.setStrokeWidth(1.7f * density);
            paint.setStrokeCap(Paint.Cap.ROUND);
            paint.setStrokeJoin(Paint.Join.ROUND);
        }
        @Override public void draw(Canvas canvas) {
            float s = size, inset = 4 * density, half = s / 2;
            if (kind == 0) {
                canvas.drawLine(inset, inset + 4 * density, inset, inset, paint);
                canvas.drawLine(inset, inset, inset + 4 * density, inset, paint);
                canvas.drawLine(s - inset - 4 * density, inset, s - inset, inset, paint);
                canvas.drawLine(s - inset, inset, s - inset, inset + 4 * density, paint);
                canvas.drawLine(s - inset, s - inset - 4 * density, s - inset, s - inset, paint);
                canvas.drawLine(s - inset, s - inset, s - inset - 4 * density, s - inset, paint);
                canvas.drawLine(inset + 4 * density, s - inset, inset, s - inset, paint);
                canvas.drawLine(inset, s - inset, inset, s - inset - 4 * density, paint);
                canvas.drawLine(inset + 3 * density, half, s - inset - 3 * density, half, paint);
            } else if (kind == 1) {
                RectF body = new RectF(inset + 2 * density, inset + density,
                        s - inset - 2 * density, s - inset);
                canvas.drawRoundRect(body, 2 * density, 2 * density, paint);
                canvas.drawLine(s * .38f, inset + density, s * .62f, inset + density, paint);
            } else {
                canvas.drawLine(inset, half, s - inset, half, paint);
                canvas.drawLine(s - inset - 4 * density, half - 4 * density, s - inset, half, paint);
                canvas.drawLine(s - inset - 4 * density, half + 4 * density, s - inset, half, paint);
            }
        }
        @Override public void setAlpha(int alpha) { paint.setAlpha(alpha); }
        @Override public void setColorFilter(android.graphics.ColorFilter filter) { paint.setColorFilter(filter); }
        @Override public int getOpacity() { return android.graphics.PixelFormat.TRANSLUCENT; }
        @Override public int getIntrinsicWidth() { return size; }
        @Override public int getIntrinsicHeight() { return size; }
    }

    private int dp(float value) {
        return Math.round(value * getResources().getDisplayMetrics().density);
    }

    private TextView text(String value, int size, int color, boolean bold) {
        TextView view = new TextView(this);
        view.setText(value);
        view.setTextSize(size);
        view.setTextColor(color);
        if (bold) view.setTypeface(Typeface.create("sans-serif-medium", Typeface.NORMAL));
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
        TextView view = text(value, 12, FAINT, true);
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
        GradientDrawable drawable = new GradientDrawable();
        drawable.setColor(color);
        drawable.setCornerRadius(dp(radius));
        if (border != 0) drawable.setStroke(dp(1), border);
        return drawable;
    }

    private GradientDrawable circle(int color) {
        GradientDrawable drawable = new GradientDrawable();
        drawable.setShape(GradientDrawable.OVAL);
        drawable.setColor(color);
        return drawable;
    }

    private void addMark(LinearLayout parent, int size) {
        parent.addView(new BrandMark(this), new LinearLayout.LayoutParams(dp(size), dp(size)));
    }

    private void addAfter(LinearLayout parent, View child, int margin) {
        LinearLayout.LayoutParams params = new LinearLayout.LayoutParams(-2, -2);
        params.leftMargin = dp(margin);
        parent.addView(child, params);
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
        params.leftMargin = index == 0 ? 0 : dp(4);
        params.rightMargin = dp(4);
        parent.addView(child, params);
    }

    private LinearLayout card(int padding, int background, int border, int radius) {
        LinearLayout view = new LinearLayout(this);
        view.setOrientation(LinearLayout.VERTICAL);
        view.setPadding(dp(padding), dp(padding - 2), dp(padding), dp(padding - 2));
        view.setBackground(round(background, radius, border));
        return view;
    }

    private Drawable buttonBackground(int style, boolean enabled) {
        int fill = style == BUTTON_PRIMARY ? GRAPHITE
                : style == BUTTON_DANGER ? RED
                : style == BUTTON_AMBER ? AMBER : SURFACE;
        int border = style == BUTTON_SECONDARY ? 0x26161614
                : style == BUTTON_DANGER ? 0x38C81E1E : fill;
        GradientDrawable normal;
        if (style == BUTTON_PRIMARY) {
            normal = new GradientDrawable(GradientDrawable.Orientation.TOP_BOTTOM,
                    new int[]{0xFF242428, 0xFF18181B});
            normal.setCornerRadius(dp(16));
            normal.setStroke(dp(1), 0x14FFFFFF);
        } else {
            normal = round(style == BUTTON_DANGER ? 0xFFFDF2F2 : fill, 16, border);
        }
        GradientDrawable disabled = round(WARM, 16, HAIR);
        StateListDrawable states = new StateListDrawable();
        states.addState(new int[]{-android.R.attr.state_enabled}, disabled);
        states.addState(new int[]{}, normal);
        int ripple = style == BUTTON_SECONDARY ? 0x17161614 : 0x30FFFFFF;
        return new RippleDrawable(ColorStateList.valueOf(ripple), states, null);
    }

    private Button button(String label, int style) {
        Button button = new Button(this);
        button.setAllCaps(false);
        button.setText(label);
        button.setTextSize(14);
        button.setTypeface(Typeface.create("sans-serif-medium", Typeface.NORMAL));
        button.setTextColor(style == BUTTON_DANGER ? RED
                : style == BUTTON_SECONDARY ? INK : Color.WHITE);
        button.setMinHeight(dp(48));
        button.setStateListAnimator(null);
        button.setPadding(dp(14), dp(8), dp(14), dp(8));
        button.setBackground(buttonBackground(style, true));
        return button;
    }

    private Button actionButton(String title, String subtitle, int style, int glyph) {
        Button button = button("", style);
        button.setGravity(Gravity.CENTER_VERTICAL | Gravity.START);
        button.setTextSize(15);
        button.setLineSpacing(dp(4), 1f);
        setActionCopy(button, title, subtitle, style == BUTTON_PRIMARY ? 0xB8FFFFFF : FAINT);
        button.setCompoundDrawablesWithIntrinsicBounds(
                new GlyphDrawable(this, glyph, style == BUTTON_PRIMARY ? Color.WHITE : INK),
                null, null, null);
        button.setCompoundDrawablePadding(dp(12));
        return button;
    }

    private void setActionCopy(Button button, String title, String subtitle, int subtitleColor) {
        SpannableStringBuilder value = new SpannableStringBuilder(title);
        value.setSpan(new StyleSpan(Typeface.BOLD), 0, title.length(), Spanned.SPAN_EXCLUSIVE_EXCLUSIVE);
        int split = value.length();
        value.append("\n").append(subtitle);
        value.setSpan(new RelativeSizeSpan(.77f), split + 1, value.length(), Spanned.SPAN_EXCLUSIVE_EXCLUSIVE);
        value.setSpan(new ForegroundColorSpan(subtitleColor), split + 1, value.length(), Spanned.SPAN_EXCLUSIVE_EXCLUSIVE);
        button.setText(value);
    }

    private Button optionButton(String label) {
        Button button = new Button(this);
        button.setAllCaps(false);
        button.setText(label);
        button.setTextSize(13);
        button.setTypeface(Typeface.create("sans-serif-medium", Typeface.NORMAL));
        button.setMinHeight(dp(42));
        button.setStateListAnimator(null);
        button.setPadding(dp(5), dp(4), dp(5), dp(4));
        return button;
    }

    private void styleSwitch(Switch view) {
        int[][] states = {new int[]{-android.R.attr.state_checked}, new int[]{}};
        view.setThumbTintList(new ColorStateList(states, new int[]{FAINT, Color.WHITE}));
        view.setTrackTintList(new ColorStateList(states, new int[]{0x33161614, GRAPHITE}));
    }

    private void updateOptionButtons() {
        String quality = MirrorService.qualityPreferred(this);
        int fps = MirrorService.fpsPreferred(this);
        for (int i = 0; i < qualityButtons.length; i++) {
            boolean on = QUALITIES[i].equals(quality);
            Button button = qualityButtons[i];
            button.setTextColor(on ? Color.WHITE : MUTED);
            button.setBackground(round(on ? GRAPHITE : SURFACE, 11, on ? GRAPHITE : HAIR));
        }
        for (int i = 0; i < frameButtons.length; i++) {
            boolean on = FRAMES[i] == fps;
            Button button = frameButtons[i];
            button.setTextColor(on ? Color.WHITE : MUTED);
            button.setBackground(round(on ? GRAPHITE : SURFACE, 11, on ? GRAPHITE : HAIR));
        }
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
            try {
                ClipboardManager clipboard = getSystemService(ClipboardManager.class);
                if (clipboard == null) throw new IllegalStateException();
                ClipData item = ClipData.newPlainText("轻投屏配对码", value);
                PersistableBundle extra = new PersistableBundle();
                extra.putBoolean("android.content.extra.IS_SENSITIVE", true);
                extra.putBoolean(CLIP_MARKER, true);
                item.getDescription().setExtras(extra);
                clipboard.setPrimaryClip(item);
                invitation = value;
                preparingView.setText("配对码已复制到剪贴板，请在系统窗口选择共享范围。");
                ui.postDelayed(() -> clearOwnedClipboard(value), MirrorService.INVITATION_TTL);
                begin(null);
            } catch (RuntimeException error) {
                invitation = null;
                MirrorService.expireInvitation(value);
                clearOwnedClipboard(value);
                preparingView.setText("未能打开系统共享，请重试。");
            }
            draw();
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
        if (!refreshing || MirrorService.active || preparing || invitation != null || nearbyRequest != null
                || pendingCode != null || findingNearby) return;
        findingNearby = true;
        final int generation = ++nearbyGeneration;
        nearbyStatus.setText("正在查找附近电脑…");
        nearbyRefresh.setEnabled(false);
        new Thread(() -> {
            List<LanDiscovery.Device> devices;
            try { devices = LanDiscovery.find(getApplicationContext()); }
            catch (Exception e) { devices = new ArrayList<>(); }
            final List<LanDiscovery.Device> found = devices;
            ui.post(() -> {
                if (generation != nearbyGeneration || isDestroyed()) return;
                findingNearby = false;
                nearbyRefresh.setEnabled(true);
                if (!refreshing || MirrorService.active || preparing || nearbyRequest != null || pendingCode != null) return;
                nearbyList.removeAllViews();
                if(found.isEmpty()) {
                    nearbyStatus.setText(MirrorService.currentLanAddress(this) == null
                            ? "请先连接 Wi-Fi。"
                            : "暂无电脑。请在电脑轻投屏选择「局域网投屏」，开启附近连接。");
                } else {
                    nearbyStatus.setText("点击电脑名称，无需扫码或输入配对码。");
                    for(LanDiscovery.Device device : found) {
                        Button b = actionButton(device.name, device.address + "  ·  点击连接", BUTTON_PRIMARY, 2);
                        b.setGravity(Gravity.CENTER_VERTICAL | Gravity.START);
                        b.setPadding(dp(14),dp(10),dp(14),dp(10));
                        b.setMinHeight(dp(64));
                        b.setOnClickListener(v -> connectNearby(device));
                        add(nearbyList,b,8,0);
                    }
                }
                ui.postDelayed(nearbyRefreshTask, 6500);
            });
        }, "clearphone-discovery").start();
    }

    private void cancelNearby() {
        LanDiscovery.Request r = nearbyRequest; nearbyRequest=null;
        if(r!=null)r.cancel();
        AlertDialog dialog=nearbyDialog;nearbyDialog=null;
        if(dialog!=null)dialog.dismiss();
        if(refreshing&&!isDestroyed())ui.post(nearbyRefreshTask);
    }

    private void connectNearby(LanDiscovery.Device device) {
        if(MirrorService.active||preparing||invitation!=null||nearbyRequest!=null||pendingCode!=null)return;
        ui.removeCallbacks(nearbyRefreshTask);
        final String id=LanDiscovery.newRequestId();
        final LanDiscovery.Request r=new LanDiscovery.Request();nearbyRequest=r;
        nearbyDialog=new AlertDialog.Builder(this)
                .setTitle("连接 " + device.name)
                .setMessage("请核对电脑上显示的确认标识是否一致，再在电脑点「允许连接」。无需输入标识。\n\n"
                        + LanDiscovery.check(device.pin,id) + "\n\n仅连接你信任的电脑。")
                .setNegativeButton("取消",(dialog,which)->cancelNearby())
                .setOnCancelListener(dialog->cancelNearby()).create();
        nearbyDialog.show();draw();
        new Thread(() -> {
            String code;
            try{code=r.pair(getApplicationContext(),device,id,Build.MODEL);}
            catch(Exception e){code=null;}
            final String result=code;
            ui.post(()->{
                if(nearbyRequest!=r||isDestroyed()||!refreshing)return;
                nearbyRequest=null;
                AlertDialog dialog=nearbyDialog;nearbyDialog=null;if(dialog!=null)dialog.dismiss();
                if(result==null){
                    nearbyStatus.setText("连接未获批准或已超时。请重试，也可使用备用扫码。");
                    ui.postDelayed(nearbyRefreshTask,3500);draw();return;
                }
                // The existing Android MediaProjection consent remains mandatory.
                begin(result);draw();
            });
        },"clearphone-nearby-pair").start();
    }

    private void revealComputerCode() {
        if (MirrorService.active || preparing || invitation != null) return;
        inlineComputer = true;
        draw();
        // Clipboard access follows the explicit Paste tap. The field still
        // needs a separate Connect tap and local validation.
        try {
            ClipboardManager manager = getSystemService(ClipboardManager.class);
            ClipData data = manager == null ? null : manager.getPrimaryClip();
            CharSequence raw = data == null || data.getItemCount() != 1 ? null : data.getItemAt(0).getText();
            if (raw != null && raw.length() <= 256) {
                String candidate = raw.toString().trim();
                ReversePair.parse(candidate);
                pairField.setText(candidate);
                pairField.setSelection(candidate.length());
            }
        } catch (RuntimeException ignored) {
        }
        pairField.requestFocus();
    }

    private void confirmComputerCode() {
        if (MirrorService.active || preparing || invitation != null) return;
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
        MediaProjectionManager manager = getSystemService(MediaProjectionManager.class);
        if (manager == null) return;
        pendingCode = value;
        Intent intent = manager.createScreenCaptureIntent();
        startActivityForResult(intent, value == null ? SCREEN : SCREEN_REVERSE);
    }

    @Override protected void onActivityResult(int request, int result, Intent data) {
        super.onActivityResult(request, result, data);
        if (request == RESUME_SCREEN) {
            long ticket = resumeTicket;
            resumeTicket = 0;
            if (ticket != 0 && result == RESULT_OK && data != null) {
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
        String value = pendingCode;
        pendingCode = null;
        String invite = request == SCREEN ? invitation : null;
        invitation = null;
        if (result != RESULT_OK || data == null
                || (request == SCREEN_REVERSE && value == null)
                || (request == SCREEN && !MirrorService.invitationIsPending(invite))) {
            if (invite != null) {
                MirrorService.expireInvitation(invite);
                clearOwnedClipboard(invite);
                preparingView.setText("未共享，配对码已失效。");
            }
            draw();
            return;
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
        ui.removeCallbacks(refresh);
        ui.post(refresh);
        ui.post(nearbyRefreshTask);
    }

    @Override protected void onPause() {
        refreshing = false;
        nearbyGeneration++;findingNearby=false;
        ui.removeCallbacks(nearbyRefreshTask);
        if(nearbyRequest!=null)cancelNearby();
        ui.removeCallbacks(refresh);
        super.onPause();
    }

    private void draw() {
        if (homeStatus == null || shareStatus == null) return;
        boolean active = MirrorService.active;
        if(wasSharing&&!active&&refreshing)ui.post(nearbyRefreshTask);
        wasSharing=active;
        homeView.setVisibility(active ? View.GONE : View.VISIBLE);
        shareView.setVisibility(active ? View.VISIBLE : View.GONE);

        boolean accessibility = TouchService.available();
        boolean control = MirrorService.controlPreferred(this);
        syncingControl = true;
        MirrorService session=MirrorService.audioSession();
        audioSwitch.setEnabled(session!=null&&pendingAudio==null);
        audioSwitch.setChecked(session!=null&&session.audioAllowed());
        if (controlSwitch.isChecked() != control) controlSwitch.setChecked(control);
        if (shareControlSwitch.isChecked() != control) shareControlSwitch.setChecked(control);
        syncingControl = false;
        String access = accessibility ? "无障碍服务已启用" : "无障碍服务尚未启用";
        accessibilityView.setText(access + " · " + (control ? "允许共享时控制" : "电脑控制已关闭"));
        accessibilityShareView.setText(access + " · " + (control ? "电脑控制已开启" : "电脑控制已关闭"));

        String ip = MirrorService.currentLanAddress(this);
        ipView.setText(ip == null ? "等待 Wi‑Fi 地址" : ip);
        diagnosticsView.setText(MirrorService.diagnostic
                + "\n证书指纹 " + fingerprint(MirrorService.tlsFingerprint));
        updateOptionButtons();

        boolean inactive = !active && !preparing && invitation == null && nearbyRequest == null && pendingCode == null;
        nearbyRefresh.setEnabled(inactive&&!findingNearby);
        scanButton.setEnabled(inactive);
        pasteButton.setEnabled(inactive);
        createButton.setEnabled(inactive);
        connectButton.setEnabled(inactive);
        pairField.setEnabled(inactive);
        homeStatus.setText(preparing ? "正在准备" : "本机待连接");
        preparingView.setVisibility(preparing || invitation != null || preparingView.getText().length() > 0
                ? View.VISIBLE : View.GONE);
        setActionCopy(createButton, preparing ? "正在准备配对码…" : "生成手机配对码",
                "让电脑主动连手机", FAINT);
        pastePanel.setVisibility(!active && inlineComputer ? View.VISIBLE : View.GONE);
        String idleStatus = MirrorService.status == null ? "" : MirrorService.status.trim();
        stateView.setVisibility(idleStatus.isEmpty() || "未共享。".equals(idleStatus)
                ? View.GONE : View.VISIBLE);
        stateView.setText(MirrorService.status);

        boolean paused = MirrorService.pausedForLock;
        boolean grant = MirrorService.grantRequired;
        String tls = MirrorService.tlsNegotiated == null || MirrorService.tlsNegotiated.isEmpty()
                ? "TLS" : MirrorService.tlsNegotiated.replace("TLSv", "TLS ");
        shareStatus.setText(grant ? "等待授权" : paused ? "锁屏暂停" : "正在共享");
        shareStatus.setTextColor(grant || paused ? AMBER : GREEN);
        shareTitle.setText(grant ? "原电脑仍已配对" : paused ? "手机已锁屏 · 画面与控制暂停" : "正在共享到你的电脑");
        shareState.setText(grant
                ? "Android 结束了上一次采集。重新同意系统共享即可恢复，无需重新扫码或输码。"
                : paused ? "原电脑的加密认证通道仍在局域网保持中。锁屏期间不采集画面也不接受触控，解锁后自动恢复。"
                : MirrorService.status);
        shareDiagnostic.setText(MirrorService.diagnostic);
        long started = MirrorService.startedAt;
        long elapsed = started > 0 ? Math.max(0, (SystemClock.elapsedRealtime() - started) / 1000L) : 0;
        String clock = String.format(Locale.US, "%02d:%02d:%02d",
                elapsed / 3600, (elapsed / 60) % 60, elapsed % 60);
        shareTimer.setText(paused || grant ? "本地连接已保留 · 解锁后恢复" : "已持续 " + clock + " · 仅本地局域网");
        String quality = MirrorService.qualityPreferred(this);
        int requested = MirrorService.fpsPreferred(this);
        shareQuality.setText(qualityLabel(quality));
        shareCap.setText(paused ? "已暂停" : MirrorService.activeFrameLimit > 0
                ? MirrorService.activeFrameLimit + " fps" : "准备中 · 上限 " + requested);
        shareTransport.setText("控制 + 画面 " + tls);
        shareTls.setText(MirrorService.tlsFingerprint == null || MirrorService.tlsFingerprint.isEmpty()
                ? "等待握手" : fingerprint(MirrorService.tlsFingerprint));
        certificate.setText(MirrorService.tlsFingerprint == null || MirrorService.tlsFingerprint.isEmpty()
                ? "证书固定在本次配对中" : "固定证书 " + fingerprint(MirrorService.tlsFingerprint));
        resumeCapture.setVisibility(grant ? View.VISIBLE : View.GONE);
        resumeCapture.setEnabled(resumeTicket == 0 && MirrorService.resumeConsentTicket() != 0);
        stopButton.setEnabled(!grant || paused);
        if (!grant) resumeTicket = 0;
    }

    private static String fingerprint(String value) {
        if (value == null || value.isEmpty()) return "等待握手";
        return value.length() > 20 ? value.substring(0, 10) + "…" + value.substring(value.length() - 10) : value;
    }
}
