package net.clearphone.mirror;

import android.app.Activity;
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
    private Button pasteButton;
    private Button createButton;
    private Button connectButton;
    private Button stopButton;
    private LinearLayout pastePanel;
    private LinearLayout morePanel;
    private EditText pairField;
    private Switch controlSwitch;
    private Switch shareControlSwitch;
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
        addMark(header, 34);
        TextView name = text("轻投屏", 17, INK, true);
        addAfter(header, name, 10);
        TextView version = mono("0.11", 12, FAINT);
        addAfter(header, version, 8);
        header.addView(new Space(this), new LinearLayout.LayoutParams(0, 1, 1));
        homeStatus = pill("本机待连接", LIGHT, MUTED);
        header.addView(homeStatus);
        add(homeView, header, 0, 0);

        add(homeView, text("把手机投到电脑", 31, INK, true), 30, 0);
        add(homeView, text("同网直连 · 无需账号 · 画面不经过云端", 14, MUTED, false), 9, 0);

        FrameLayout artwork = new FrameLayout(this);
        artwork.setBackground(round(SURFACE, 24, HAIR));
        artwork.setClipToOutline(true);
        HeroArtwork drawing = new HeroArtwork(this);
        drawing.setContentDescription("两台设备在局域网中建立本地连接");
        artwork.addView(drawing, new FrameLayout.LayoutParams(-1, -1));
        LinearLayout.LayoutParams artParams = new LinearLayout.LayoutParams(-1, dp(176));
        artParams.topMargin = dp(22);
        homeView.addView(artwork, artParams);

        LinearLayout network = new LinearLayout(this);
        network.setGravity(Gravity.CENTER_VERTICAL);
        network.setPadding(dp(4), 0, dp(4), 0);
        View led = new View(this);
        led.setBackground(circle(GREEN));
        network.addView(led, new LinearLayout.LayoutParams(dp(7), dp(7)));
        TextView local = text("局域网直连", 13, INK, true);
        addAfter(network, local, 9);
        ipView = mono("", 12, MUTED);
        ipView.setGravity(Gravity.END);
        network.addView(ipView, new LinearLayout.LayoutParams(0, -2, 1));
        add(homeView, network, 11, 0);

        add(homeView, section("连接电脑"), 28, 0);
        scanButton = button("扫描电脑二维码", BUTTON_PRIMARY);
        scanButton.setOnClickListener(view -> {
            if (!MirrorService.active) startActivityForResult(new Intent(this, PairScanActivity.class), SCAN_PC);
        });
        add(homeView, scanButton, 11, 0);
        pasteButton = button("粘贴电脑配对码", BUTTON_SECONDARY);
        pasteButton.setOnClickListener(view -> revealComputerCode());
        add(homeView, pasteButton, 9, 0);
        createButton = button("生成手机配对码", BUTTON_SECONDARY);
        createButton.setOnClickListener(view -> generateAndShare());
        add(homeView, createButton, 9, 0);
        preparingView = text("", 13, MUTED, false);
        preparingView.setGravity(Gravity.CENTER);
        preparingView.setVisibility(View.GONE);
        add(homeView, preparingView, 8, 0);

        pastePanel = card(16, LIGHT, WARM, 18);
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
        pairField.setBackground(round(SURFACE, 12, HAIR));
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

        LinearLayout control = card(18, SURFACE, HAIR, 20);
        add(homeView, control, 22, 0);
        LinearLayout controlTitle = new LinearLayout(this);
        controlTitle.setGravity(Gravity.CENTER_VERTICAL);
        TextView controlName = text("电脑控制手机", 16, INK, true);
        controlTitle.addView(controlName, new LinearLayout.LayoutParams(0, -2, 1));
        controlSwitch = new Switch(this);
        styleSwitch(controlSwitch);
        controlSwitch.setOnCheckedChangeListener((button, checked) -> {
            if (!syncingControl) {
                MirrorService.setControlPreference(this, checked);
                draw();
            }
        });
        controlTitle.addView(controlSwitch);
        add(control, controlTitle, 0, 0);
        accessibilityView = text("", 13, MUTED, false);
        add(control, accessibilityView, 5, 0);
        Button openAccessibility = button("打开无障碍设置", BUTTON_SECONDARY);
        openAccessibility.setOnClickListener(view ->
                startActivity(new Intent(Settings.ACTION_ACCESSIBILITY_SETTINGS)));
        add(control, openAccessibility, 12, 0);
        add(control, text("仅在你确认屏幕共享并完成配对后生效。系统隐藏的密码、解锁和受保护内容不会被投出。",
                12, FAINT, false), 10, 0);

        LinearLayout moreHeader = new LinearLayout(this);
        moreHeader.setGravity(Gravity.CENTER_VERTICAL);
        moreHeader.setPadding(dp(4), dp(8), dp(4), dp(8));
        moreLabel = text("更多设置", 14, MUTED, true);
        moreHeader.addView(moreLabel, new LinearLayout.LayoutParams(0, -2, 1));
        TextView chevron = text("＋", 18, FAINT, false);
        moreHeader.addView(chevron);
        moreHeader.setOnClickListener(view -> {
            moreOpen = !moreOpen;
            morePanel.setVisibility(moreOpen ? View.VISIBLE : View.GONE);
            moreLabel.setText(moreOpen ? "收起设置" : "更多设置");
            chevron.setText(moreOpen ? "－" : "＋");
        });
        add(homeView, moreHeader, 12, 0);

        morePanel = card(16, LIGHT, HAIR, 18);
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
        add(homeView, text("锁屏时暂停画面与触控。Android 保留本次共享授权时，解锁后会自动恢复。系统结束共享后仍需在手机上确认重新授权，但原电脑无需重新输码。",
                12, FAINT, false), 18, 0);
    }

    private void buildSharing() {
        LinearLayout header = new LinearLayout(this);
        header.setGravity(Gravity.CENTER_VERTICAL);
        addMark(header, 34);
        addAfter(header, text("轻投屏", 17, INK, true), 10);
        header.addView(new Space(this), new LinearLayout.LayoutParams(0, 1, 1));
        shareStatus = pill("准备中", LIGHT, MUTED);
        header.addView(shareStatus);
        add(shareView, header, 0, 0);

        LinearLayout session = new LinearLayout(this);
        session.setOrientation(LinearLayout.VERTICAL);
        GradientDrawable dark = new GradientDrawable(GradientDrawable.Orientation.TOP_BOTTOM,
                new int[]{0xFF29292D, 0xFF17171A});
        dark.setCornerRadius(dp(24));
        dark.setStroke(dp(1), 0xFF35353A);
        session.setBackground(dark);
        session.setPadding(dp(22), dp(20), dp(22), dp(22));
        add(shareView, session, 24, 0);
        LinearLayout live = new LinearLayout(this);
        live.setGravity(Gravity.CENTER_VERTICAL);
        View led = new View(this);
        led.setBackground(circle(GREEN));
        live.addView(led, new LinearLayout.LayoutParams(dp(7), dp(7)));
        TextView liveLabel = text("本地共享会话", 12, 0xB3FFFFFF, true);
        addAfter(live, liveLabel, 9);
        add(session, live, 0, 0);
        shareTitle = text("正在连接", 27, Color.WHITE, true);
        add(session, shareTitle, 24, 0);
        shareTimer = mono("00:00:00", 38, Color.WHITE);
        add(session, shareTimer, 5, 0);
        shareState = text("", 13, 0xCCFFFFFF, false);
        shareState.setLineSpacing(dp(3), 1f);
        add(session, shareState, 8, 0);
        resumeCapture = button("重新授权屏幕", BUTTON_AMBER);
        resumeCapture.setOnClickListener(view -> requestResumeConsent());
        add(session, resumeCapture, 17, 0);

        add(shareView, section("本次共享"), 25, 0);
        GridLayout grid = new GridLayout(this);
        grid.setColumnCount(2);
        grid.setUseDefaultMargins(false);
        ((LinearLayout.LayoutParams) add(shareView, grid, 10, 0)).gravity = -2;
        shareQuality = gridCell(grid, 0, 0, "画质");
        shareCap = gridCell(grid, 0, 1, "编码上限");
        shareTransport = gridCell(grid, 1, 0, "连接");
        shareTls = gridCell(grid, 1, 1, "安全");
        certificate = mono("", 11, FAINT);
        certificate.setLineSpacing(dp(2), 1f);
        add(shareView, certificate, 9, 4);

        LinearLayout control = card(18, SURFACE, HAIR, 20);
        add(shareView, control, 18, 0);
        LinearLayout controlTitle = new LinearLayout(this);
        controlTitle.setGravity(Gravity.CENTER_VERTICAL);
        controlTitle.addView(text("允许电脑控制", 16, INK, true), new LinearLayout.LayoutParams(0, -2, 1));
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
        accessibilityShareView = text("", 13, MUTED, false);
        add(control, accessibilityShareView, 5, 0);
        Button openAccessibility = button("打开无障碍设置", BUTTON_SECONDARY);
        openAccessibility.setOnClickListener(view ->
                startActivity(new Intent(Settings.ACTION_ACCESSIBILITY_SETTINGS)));
        add(control, openAccessibility, 12, 0);

        LinearLayout diagnostic = card(16, LIGHT, HAIR, 18);
        add(shareView, diagnostic, 14, 0);
        add(diagnostic, text("连接诊断", 13, MUTED, true), 0, 0);
        shareDiagnostic = mono("", 12, MUTED);
        shareDiagnostic.setLineSpacing(dp(3), 1f);
        add(diagnostic, shareDiagnostic, 7, 0);

        stopButton = button("停止共享", BUTTON_DANGER);
        stopButton.setOnClickListener(view -> {
            MirrorService.stopSharing();
            draw();
        });
        add(shareView, stopButton, 16, 0);
        add(shareView, text("停止后当前配对码立即失效，电脑需要重新配对。锁屏期间画面和触控会暂停。如果 Android 结束屏幕共享授权，解锁后需要点「重新授权屏幕」，无需重新输配对码。",
                12, FAINT, false), 17, 2);
    }

    private TextView gridCell(GridLayout grid, int row, int column, String label) {
        LinearLayout cell = new LinearLayout(this);
        cell.setOrientation(LinearLayout.VERTICAL);
        cell.setPadding(dp(14), dp(14), dp(14), dp(14));
        cell.setBackground(round(LIGHT, 15, HAIR));
        add(cell, text(label, 12, FAINT, false), 0, 0);
        TextView value = text("—", 16, INK, true);
        add(cell, value, 6, 0);
        GridLayout.LayoutParams lp = new GridLayout.LayoutParams();
        lp.width = 0;
        lp.height = -2;
        lp.columnSpec = GridLayout.spec(column, 1f);
        lp.rowSpec = GridLayout.spec(row);
        int gap = dp(4);
        lp.setMargins(column == 0 ? 0 : gap, row == 0 ? 0 : gap, column == 0 ? gap : 0, 0);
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
        int border = style == BUTTON_SECONDARY ? HAIR : fill;
        GradientDrawable normal = round(fill, 14, border);
        GradientDrawable disabled = round(WARM, 14, HAIR);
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
        button.setTextSize(15);
        button.setTypeface(Typeface.create("sans-serif-medium", Typeface.NORMAL));
        button.setTextColor(style == BUTTON_SECONDARY ? INK : Color.WHITE);
        button.setMinHeight(dp(52));
        button.setStateListAnimator(null);
        button.setPadding(dp(14), dp(8), dp(14), dp(8));
        button.setBackground(buttonBackground(style, true));
        return button;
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
        view.setTrackTintList(new ColorStateList(states, new int[]{0x33161614, GREEN}));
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

    @Override protected void onResume() {
        super.onResume();
        refreshing = true;
        ui.removeCallbacks(refresh);
        ui.post(refresh);
    }

    @Override protected void onPause() {
        refreshing = false;
        ui.removeCallbacks(refresh);
        super.onPause();
    }

    private void draw() {
        if (homeStatus == null || shareStatus == null) return;
        boolean active = MirrorService.active;
        homeView.setVisibility(active ? View.GONE : View.VISIBLE);
        shareView.setVisibility(active ? View.VISIBLE : View.GONE);

        boolean accessibility = TouchService.available();
        boolean control = MirrorService.controlPreferred(this);
        syncingControl = true;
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

        boolean inactive = !active && !preparing && invitation == null;
        scanButton.setEnabled(inactive);
        pasteButton.setEnabled(inactive);
        createButton.setEnabled(inactive);
        connectButton.setEnabled(inactive);
        pairField.setEnabled(inactive);
        homeStatus.setText(preparing ? "正在准备" : "本机待连接");
        preparingView.setVisibility(preparing || invitation != null || preparingView.getText().length() > 0
                ? View.VISIBLE : View.GONE);
        createButton.setText(preparing ? "正在准备配对码…" : "生成手机配对码");
        pastePanel.setVisibility(!active && inlineComputer ? View.VISIBLE : View.GONE);
        stateView.setVisibility(MirrorService.status.trim().isEmpty() ? View.GONE : View.VISIBLE);
        stateView.setText(MirrorService.status);

        boolean paused = MirrorService.pausedForLock;
        boolean grant = MirrorService.grantRequired;
        String tls = MirrorService.tlsNegotiated == null || MirrorService.tlsNegotiated.isEmpty()
                ? "TLS" : MirrorService.tlsNegotiated.replace("TLSv", "TLS ");
        shareStatus.setText(grant ? "等待授权" : paused ? "锁屏暂停" : "正在共享");
        shareStatus.setTextColor(grant || paused ? AMBER : GREEN);
        shareTitle.setText(grant ? "等待 Android 确认" : paused ? "画面已暂停" : "正在共享屏幕");
        shareState.setText(MirrorService.status);
        shareDiagnostic.setText(MirrorService.diagnostic);
        long started = MirrorService.startedAt;
        long elapsed = started > 0 ? Math.max(0, (SystemClock.elapsedRealtime() - started) / 1000L) : 0;
        shareTimer.setText(String.format(Locale.US, "%02d:%02d:%02d",
                elapsed / 3600, (elapsed / 60) % 60, elapsed % 60));
        String quality = MirrorService.qualityPreferred(this);
        int requested = MirrorService.fpsPreferred(this);
        shareQuality.setText(qualityLabel(quality));
        shareCap.setText(paused ? "已暂停" : MirrorService.activeFrameLimit > 0
                ? MirrorService.activeFrameLimit + " fps" : "准备中 · 上限 " + requested);
        shareTransport.setText("局域网");
        shareTls.setText(tls);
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
