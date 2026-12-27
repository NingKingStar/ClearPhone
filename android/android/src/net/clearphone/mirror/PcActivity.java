package net.clearphone.mirror;

import android.app.*;
import android.content.*;
import android.content.res.Configuration;
import android.graphics.*;
import android.media.*;
import android.net.Uri;
import android.os.*;
import android.view.*;
import android.widget.*;
import org.json.JSONObject;
import java.io.*;
import java.nio.charset.StandardCharsets;
import java.util.*;
import static net.clearphone.mirror.PlatinumUi.*;

public final class PcActivity extends Activity {
    volatile PcLink link;
    final BroadcastReceiver screenOff = new BroadcastReceiver() {
        @Override
        public void onReceive(Context c, Intent intent) {
            stop("锁屏已断开");
        }
    };
    FrameLayout root, stage;
    TextureView video;
    PcTouch touch;
    PcMouse mouse;
    PcIme ime;
    ScrollView menu;
    View shade;
    PcControls controls;
    PcKeyPanel deck;
    boolean restoreBar;
    TextView status, stats, privilegeHint;
    LinearLayout nearby, bar, editBar, quickBar;
    Button handle, gameSwitch, cancelRetry;
    boolean menuLeft;
    float menuOffset;
    Spinner height, fps, rate;
    CheckBox control, audio, mute, adaptive;
    boolean syncing, resumed;
    volatile boolean choosing;
    volatile boolean recording;
    ClipboardManager clipboard;
    // The reader checks occupancy without waiting on the main thread. Only
    // the UI thread changes the pending transfer or starts a save.
    private volatile PcFileReceiver.Transfer pending;
    private PcLink fileOwner;
    private boolean saving;
    int attempts;
    private String retryHost;

    int d(int px) {
        return dp(this, px);
    }
    TextView label(String text, int size) {
        TextView v = new TextView(this);
        v.setText(text);
        v.setTextSize(size);
        v.setTextColor(INK);
        v.setPadding(d(8), d(8), d(8), d(8));
        return v;
    }
    Button button(String name, Runnable run) {
        Button b = new Button(this);
        b.setText(name);
        b.setAllCaps(false);
        b.setTextColor(INK);
        b.setTextSize(14);
        b.setBackground(buttonBackground(this, BUTTON_SECONDARY, true));
        b.setPadding(d(13), 0, d(13), 0);
        b.setOnClickListener(v -> run.run());
        return b;
    }
    LinearLayout column() {
        LinearLayout l = new LinearLayout(this);
        l.setOrientation(LinearLayout.VERTICAL);
        return l;
    }
    void add(LinearLayout l, View v) {
        LinearLayout.LayoutParams p = new LinearLayout.LayoutParams(-1, -2);
        p.topMargin = d(6);
        l.addView(v, p);
    }
    Spinner choice(LinearLayout list, String title, Integer... values) {
        LinearLayout row = new LinearLayout(this);
        row.setGravity(Gravity.CENTER_VERTICAL);
        row.addView(label(title, 15), new LinearLayout.LayoutParams(0, -2, 1));
        Spinner s = new Spinner(this);
        s.setAdapter(new ArrayAdapter<Integer>(this, android.R.layout.simple_spinner_dropdown_item, values));
        row.addView(s, d(132), d(44));
        add(list, row);
        return s;
    }
    CheckBox box(LinearLayout l, String title, boolean checked) {
        CheckBox b = new CheckBox(this);
        b.setText(title);
        b.setTextColor(INK);
        b.setChecked(checked);
        l.addView(b);
        return b;
    }
    @Override
    public void onCreate(Bundle saved) {
        super.onCreate(saved);
        registerReceiver(screenOff, new IntentFilter(Intent.ACTION_SCREEN_OFF));
        clipboard = getSystemService(ClipboardManager.class);
        clipboard.addPrimaryClipChangedListener(clipListener);
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_SECURE);
        root = new FrameLayout(this);
        root.setBackgroundColor(BG);
        setContentView(root);
        ScrollView scroll = new ScrollView(this);
        scroll.setFitsSystemWindows(true);
        root.addView(scroll);
        LinearLayout home = column();
        home.setPadding(d(20), d(38), d(20), d(46));
        scroll.addView(home);
        TextView title = label("电脑直控", 27);
        title.setTypeface(Typeface.DEFAULT_BOLD);
        home.addView(title);
        home.addView(label("在同一局域网的电脑上开启被控。首次授权后，点电脑即可重连。", 14));
        LinearLayout row = new LinearLayout(this);
        row.addView(button("刷新附近电脑", this::scan), new LinearLayout.LayoutParams(0, -2, 1));
        row.addView(button("扫码配对",
                           ()
                               -> startActivityForResult(
                                   new Intent(this, PairScanActivity.class).putExtra("pc", true), 1)),
                    new LinearLayout.LayoutParams(0, -2, 1));
        add(home, row);
        status = label("正在查找…", 14);
        home.addView(status);
        nearby = column();
        home.addView(nearby);
        cancelRetry = button("取消重连", this::scan);
        add(home, cancelRetry);
        showRetry(false);
        LinearLayout sheet = column();
        sheet.setBackground(round(this, SURFACE, 22, HAIR));
        sheet.setPadding(d(10), d(10), d(10), d(10));
        add(home, sheet);
        control = box(sheet, "请求操控权限（关闭时仅观看）", getPreferences(0).getBoolean("pcControl", true));
        height = choice(sheet, "分辨率上限 · 短边", 1080, 720, 1440, 2160);
        fps = choice(sheet, "帧率上限", 60, 30, 90, 120, 144);
        rate = choice(sheet, "固定码率 · Mbps", 16, 8, 12, 24, 32, 48, 64, 80);
        adaptive = box(sheet, "主动开启自适应码率", false);
        audio = box(sheet, "播放电脑声音", true);
        mute = box(sheet, "同时将电脑静音（需操控权限）", false);
        add(home, button("可信电脑  ·  局域网唤醒与忘记", this::hosts));
        add(home, button("游戏映射  ·  编辑、导入与导出", this::mapping));
        stage = new FrameLayout(this);
        stage.setBackgroundColor(Color.BLACK);
        root.addView(stage);
        video = new TextureView(this);
        video.setSurfaceTextureListener(new TextureView.SurfaceTextureListener() {
            @Override public void onSurfaceTextureAvailable(SurfaceTexture texture, int w, int h) {}
            @Override public void onSurfaceTextureSizeChanged(SurfaceTexture texture, int w, int h) {}
            @Override public boolean onSurfaceTextureDestroyed(SurfaceTexture texture) { return true; }
            @Override public void onSurfaceTextureUpdated(SurfaceTexture texture) {
                if (link != null)
                    link.textureUpdated(texture.getTimestamp(), System.nanoTime());
            }
        });
        stage.addView(video, new FrameLayout.LayoutParams(-1, -1, Gravity.CENTER));
        touch = new PcTouch(this);
        stage.addView(touch);
        stats = label("", 11);
        stats.setTextColor(Color.WHITE);
        stats.setBackgroundColor(0x84000000);
        LinearLayout notices = column();
        notices.setGravity(Gravity.CENTER_HORIZONTAL);
        privilegeHint = label("电脑当前窗口权限较高，可能无法操控", 12);
        privilegeHint.setTextColor(0xffffdea1);
        privilegeHint.setBackground(round(this, 0xe021252f, 12, 0));
        privilegeHint.setVisibility(View.GONE);
        notices.addView(privilegeHint);
        notices.addView(stats);
        stage.addView(notices, new FrameLayout.LayoutParams(-2, -2, Gravity.TOP | Gravity.CENTER_HORIZONTAL));
        bar = column();
        bar.setPadding(d(8), d(7), d(8), d(7));
        controls = new PcControls(this);
        shade = new View(this);
        shade.setVisibility(View.GONE);
        shade.setElevation(d(7));
        shade.setOnClickListener(v -> controls.dismiss());
        stage.addView(shade);
        menu = new ScrollView(this);
        menu.setElevation(d(8));
        menu.setBackground(round(this, SHELL, 20, HAIR_STRONG));
        menu.addView(bar);
        menu.setVisibility(View.GONE);
        FrameLayout.LayoutParams bp =
            new FrameLayout.LayoutParams(d(294), -2, Gravity.END | Gravity.CENTER_VERTICAL);
        bp.setMargins(d(8), d(12), d(62), d(12));
        stage.addView(menu, bp);
        handle = button("☰", controls::toggle);
        handle.setBackground(PlatinumUi.circle(this, 0xeb21252f, 0x60ffffff));
        handle.setTextColor(Color.WHITE);
        handle.setPadding(0, 0, 0, 0);
        handle.setTextSize(18);
        handle.setElevation(d(9));
        menuLeft = getPreferences(0).getBoolean("pcMenuLeft", false);
        menuOffset = getPreferences(0).getFloat("pcMenuOffset", 0);
        handle.setContentDescription("操作菜单，拖动到屏幕任一侧");
        handle.setOnTouchListener(new View.OnTouchListener() {
            float start, startX, offset, anchor;
            boolean moved;
            public boolean onTouch(View v, MotionEvent e) {
                switch (e.getActionMasked()) {
                case MotionEvent.ACTION_DOWN:
                    start = e.getRawY();
                    startX = e.getRawX();
                    offset = v.getTranslationY();
                    anchor = v.getX();
                    moved = false;
                    break;
                case MotionEvent.ACTION_MOVE:
                case MotionEvent.ACTION_UP:
                    float dy = e.getRawY() - start, dx = e.getRawX() - startX;
                    moved |= Math.hypot(dx, dy) > d(6);
                    if (moved) {
                        v.setX(Math.max(d(8), Math.min(stage.getWidth() - v.getWidth() - d(8), anchor + dx)));
                        v.setTranslationY(PcTouch.clamp(offset + dy, handleLimit()));
                        placeGameSwitch();
                    }
                    if (e.getActionMasked() != MotionEvent.ACTION_UP)
                        break;
                    if ((e.getFlags() & MotionEvent.FLAG_CANCELED) != 0) {
                        placeMenu();
                        break;
                    }
                    if (!moved)
                        v.performClick();
                    else {
                        menuLeft = v.getX() + v.getWidth() / 2f < stage.getWidth() / 2f;
                        menuOffset = v.getTranslationY() / Math.max(1, handleLimit());
                        getPreferences(0).edit().putBoolean("pcMenuLeft", menuLeft)
                            .putFloat("pcMenuOffset", menuOffset).apply();
                        placeMenu();
                        mouse.place();
                    }
                    break;
                case MotionEvent.ACTION_CANCEL:
                    placeMenu();
                    mouse.place();
                    break;
                }
                return true;
            }
        });
        FrameLayout.LayoutParams hp =
            new FrameLayout.LayoutParams(d(46), d(46), Gravity.RIGHT | Gravity.CENTER_VERTICAL);
        hp.rightMargin = d(8);
        stage.addView(handle, hp);
        gameSwitch = button("点菜单", this::toggleGameTap);
        gameSwitch.setTextSize(13);
        gameSwitch.setPadding(0, 0, 0, 0);
        gameSwitch.setElevation(d(6));
        gameSwitch.setVisibility(View.GONE);
        gameSwitch.setBackground(surfaceRipple(this, round(this, 0xeef6f7fa, 18, HAIR_STRONG), 18, false));
        stage.addView(gameSwitch, new FrameLayout.LayoutParams(d(58), d(44), Gravity.TOP | Gravity.LEFT));
        mouse = new PcMouse(this);
        stage.addView(mouse, new FrameLayout.LayoutParams(d(46), d(46), Gravity.LEFT | Gravity.TOP));
        ime = new PcIme(this);
        stage.addView(ime, new FrameLayout.LayoutParams(1, 1, Gravity.TOP | Gravity.LEFT));
        root.setOnApplyWindowInsetsListener((v, insets) -> {
            ime.insets(insets);
            return v.onApplyWindowInsets(insets);
        });
        quickBar = overlay(Gravity.BOTTOM);
        quickKey("左键", -1);
        quickKey("右键", -2);
        quickKey("Ctrl", 17);
        quickKey("Shift", 16);
        quickKey("Alt", 18);
        deck = new PcKeyPanel(this);
        FrameLayout.LayoutParams keys =
            new FrameLayout.LayoutParams(-1, -2, Gravity.BOTTOM | Gravity.CENTER_HORIZONTAL);
        keys.setMargins(d(8), d(10), d(8), d(10));
        stage.addView(deck, keys);
        editBar = overlay(Gravity.TOP);
        editBar.addView(button("取消", () -> finishLayout(false)));
        editBar.addView(button("保存布局", () -> finishLayout(true)));
        stage.setVisibility(View.INVISIBLE);
        stage.addOnLayoutChangeListener((v, l, t, r, b, ol, ot, or, ob) -> {
            if (or > ol && ob > ot && (r - l != or - ol || b - t != ob - ot))
                touch.release();
            int width = Math.min(d(294), Math.max(1, r - l - bp.leftMargin - bp.rightMargin));
            if (bp.width != width) {
                bp.width = width;
                menu.setLayoutParams(bp);
            }
            placeMenu();
            touch.layoutVideo();
            mouse.place();
        });
        scan();
    }
    float handleLimit() {
        return Math.max(0, (stage.getHeight() - handle.getHeight()) / 2f - d(12));
    }
    void placeMenu() {
        if (handle.getWidth() == 0)
            return;
        handle.setX(menuLeft ? d(8) : stage.getWidth() - handle.getWidth() - d(8));
        handle.setTranslationY(menuOffset * handleLimit());
        placeGameSwitch();
        FrameLayout.LayoutParams p = (FrameLayout.LayoutParams)menu.getLayoutParams();
        int gravity = Gravity.CENTER_VERTICAL | (menuLeft ? Gravity.LEFT : Gravity.RIGHT);
        if (p.gravity != gravity) {
            p.gravity = gravity;
            p.leftMargin = d(menuLeft ? 62 : 8);
            p.rightMargin = d(menuLeft ? 8 : 62);
            menu.setLayoutParams(p);
        }
    }
    private void placeGameSwitch() {
        if (gameSwitch.getVisibility() != View.VISIBLE)
            return;
        float x = handle.getX() + (handle.getWidth() - d(58)) * .5f;
        float y = handle.getY();
        gameSwitch.setX(Math.max(d(4), Math.min(stage.getWidth() - d(62), x)));
        gameSwitch.setY(y >= d(60) ? y - d(50) : y + handle.getHeight() + d(6));
    }
    void updateGameSwitch() {
        boolean show = (touch.mode == 2 || touch.gameTap) && canType() && !deckOpen() &&
                       handle.getVisibility() == View.VISIBLE && menu.getVisibility() != View.VISIBLE;
        gameSwitch.setVisibility(show ? View.VISIBLE : View.GONE);
        if (show) {
            gameSwitch.setText(touch.gameTap ? "回视角" : "点菜单");
            gameSwitch.setContentDescription(touch.gameTap ? "回视角，恢复摇杆和游戏键" : "点菜单，直接点按游戏画面");
            placeGameSwitch();
        }
    }
    void toggleGameTap() {
        if (!gameSwitch.isShown() || !canType() || !resumed || !hasWindowFocus() ||
            deckOpen() || menu.isShown())
            return;
        ime.close();
        touch.toggleGameTap();
    }
    LinearLayout overlay(int gravity) {
        LinearLayout row = new LinearLayout(this);
        row.setClickable(true);
        row.setBackground(round(this, SHELL, 16, HAIR));
        row.setPadding(d(3), d(3), d(3), d(3));
        row.setVisibility(View.GONE);
        FrameLayout.LayoutParams p = new FrameLayout.LayoutParams(-2, -2, gravity | Gravity.CENTER_HORIZONTAL);
        p.setMargins(d(8), d(16), d(8), d(16));
        stage.addView(row, p);
        return row;
    }
    void quickKey(String title, int code) {
        Button b = button(title, () -> touch.combo(new int[] {code}));
        b.setPadding(0, 0, 0, 0);
        b.setMinWidth(0);
        b.setMinimumWidth(0);
        b.setOnTouchListener((v, e) -> {
            int a = e.getActionMasked();
            if (a == MotionEvent.ACTION_DOWN || a == MotionEvent.ACTION_UP || a == MotionEvent.ACTION_CANCEL) {
                if (a != MotionEvent.ACTION_DOWN && !v.isPressed())
                    return true;
                v.setPressed(a == MotionEvent.ACTION_DOWN);
                touch.quick(code, a == MotionEvent.ACTION_DOWN);
            }
            return true;
        });
        quickBar.addView(b, new LinearLayout.LayoutParams(d(57), d(44)));
    }
    void finishLayout(boolean save) {
        touch.endEdit(save);
        editBar.setVisibility(View.GONE);
        handle.setVisibility(View.VISIBLE);
        updateGameSwitch();
    }
    void showPrivilegeHint() {
        boolean show = link != null && link.control && link.higherPrivilege && !isInPictureInPictureMode();
        privilegeHint.setVisibility(show ? View.VISIBLE : View.GONE);
    }
    void message(String text) {
        status.setText(text);
        stats.setText(text);
    }
    void toast(String text) {
        Toast.makeText(this, text, Toast.LENGTH_SHORT).show();
    }
    int scans;
    // Keep the discovered hosts intact while an automatic retry is pending.
    private void showRetry(boolean pending) {
        if (!pending)
            retryHost = null;
        nearby.setVisibility(pending ? View.GONE : View.VISIBLE);
        cancelRetry.setVisibility(pending ? View.VISIBLE : View.GONE);
    }
    private void clearRetry() {
        ++scans;
        attempts = 0;
        showRetry(false);
    }
    void scan() {
        clearRetry();
        final int id = scans;
        nearby.removeAllViews();
        message("正在查找附近电脑…");
        new Thread(() -> {
            try {
                List<String> offers = PcLink.find(this);
                runOnUiThread(() -> {
                    if (scans != id || link != null)
                        return;
                    message(offers.isEmpty() ? "未发现电脑，可尝试扫码" : "选择电脑");
                    for (String value : offers) {
                        String ip = ReversePair.pc(value).address.getHostAddress();
                        Button b = button("连接   ·   " + ip, () -> join(value));
                        b.setTextColor(Color.WHITE);
                        b.setBackground(obsidian(this, 15));
                        add(nearby, b);
                    }
                });
            } catch (Exception e) {
                android.util.Log.w("PcLink", "Discovery: " + e);
                runOnUiThread(() -> {
                    if (scans == id)
                        message(LanDiscovery.wifi(this) == null ? "请连接同一 Wi-Fi 后刷新"
                                                                : "发现受限，请检查 VPN 及本地网络访问权限");
                });
            }
        }).start();
    }
    void hosts() {
        SharedPreferences p = getSharedPreferences("pc-hosts", 0);
        String[] ids = p.getAll().keySet().toArray(new String[0]);
        if (ids.length == 0) {
            toast("暂无可信电脑");
            return;
        }
        String[] labels = new String[ids.length];
        for (int i = 0; i < ids.length; i++)
            labels[i] = (getPreferences(0).getBoolean("pcAdmin." + ids[i], false) ? "管理员  ·  " : "")
                        + ids[i].substring(0, 8) + "  ·  " + p.getString(ids[i], "");
        new AlertDialog.Builder(this)
            .setTitle("已记住的电脑")
            .setItems(labels,
                      (dialog, i)
                          -> new AlertDialog.Builder(this)
                                 .setTitle(labels[i])
                                 .setPositiveButton(
                                     "唤醒", (d, k) -> new Thread(() -> {
                                                           try {
                                                               PcLink.wake(this, p.getString(ids[i], ""));
                                                               runOnUiThread(() -> toast("已发送唤醒包"));
                                                           } catch (Exception e) {
                                                               runOnUiThread(
                                                                   () -> toast("请检查 Wi-Fi 和网卡地址"));
                                                           }
                                                       }).start())
                                 .setNegativeButton("忘记", (d, k) -> forgetHost(ids[i]))
                                 .show())
            .show();
    }
    void forgetHost(String id) {
        if (id.equals(retryHost))
            stop("已忘记电脑，重连已取消");
        getSharedPreferences("pc-hosts", 0).edit().remove(id).apply();
        getPreferences(0).edit().remove("pcAdmin." + id).apply();
    }
    void join(String code) {
        join(code, false);
    }
    private boolean retryInForeground() {
        return resumed && !choosing && hasWindowFocus() && !isFinishing();
    }
    private void join(String code, boolean automatic) {
        if (link != null)
            return;
        if (automatic)
            ++scans;
        else
            clearRetry();
        video.setAlpha(0.01f);
        touch.reset();
        touch.cursor(-1, -1);
        stage.setVisibility(View.VISIBLE);
        immersive();
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        message("正在验证电脑…");
        controls.reset(null);
        add(bar, button("取消连接", () -> stop("已取消")));
        stats.setVisibility(View.VISIBLE);
        hideMenu();
        JSONObject options =
            PcLink.json("height", height.getSelectedItem(), "fps", fps.getSelectedItem(), "rate",
                        rate.getSelectedItem(), "audio", audio.isChecked(), "mute", mute.isChecked(),
                        "adaptive", adaptive.isChecked(), "control", control.isChecked());
        int id = scans;
        video.post(new Runnable() {
            public void run() {
                if (id != scans || isFinishing())
                    return;
                // The activity can pause after the timer fires but before the surface is ready.
                if (automatic && !retryInForeground()) {
                    stop("重连已取消，请重新连接");
                    return;
                }
                if (!video.isAvailable()) {
                    video.postDelayed(this, 60);
                    return;
                }
                link = new PcLink(PcActivity.this, new Surface(video.getSurfaceTexture()), code, options);
                new Thread(link::run, "pc-stream").start();
            }
        });
    }
    void immersive() {
        getWindow().getDecorView().setSystemUiVisibility(5894);
    }
    void size(int w, int h, int refresh) {
        video.setAlpha(1f);
        if (touch.width != w || touch.height != h) {
            touch.release();
            touch.width = w;
            touch.height = h;
            touch.reset();
        }
        if (Build.VERSION.SDK_INT >= 30 && link != null && video.isAvailable()) {
            Surface s = new Surface(video.getSurfaceTexture());
            s.setFrameRate(refresh, Surface.FRAME_RATE_COMPATIBILITY_DEFAULT);
            s.release();
        }
    }
    void hideMenu() {
        menu.setVisibility(View.GONE);
        shade.setVisibility(View.GONE);
        updateGameSwitch();
    }
    boolean deckOpen() {
        return deck != null && deck.getVisibility() == View.VISIBLE;
    }
    boolean canType() {
        return link != null && link.control && !touch.editing && !isInPictureInPictureMode();
    }
    void openKeys(boolean shortcuts) {
        if (!canType())
            return;
        ime.close();
        hideMenu();
        mouse.hide();
        if (!deckOpen())
            restoreBar = quickBar.isShown();
        quickBar.setVisibility(View.GONE);
        handle.setVisibility(View.GONE);
        deck.show(shortcuts);
        updateGameSwitch();
    }
    void closeKeys() {
        touch.release();
        deck.hide();
        handle.setVisibility(View.VISIBLE);
        updateGameSwitch();
        quickBar.setVisibility(restoreBar && canType() ? View.VISIBLE : View.GONE);
        mouse.show(mouse.expanded);
    }
    void textInput() {
        ime.open();
    }
    void connected(PcLink pc) {
        if (pc != link)
            return;
        showRetry(false);
        // Follow the mode actually granted, including a downgrade to view only.
        control.setChecked(pc.control);
        getPreferences(0).edit().putBoolean("pcControl", pc.control).apply();
        controls.reset(pc);
        mouse.show(false);
        if (pc.administrator && pc.control)
            toast("已连接 · 管理员操控");
        else if (!pc.control)
            toast("仅观看");
        else if (pc.pad)
            toast("虚拟手柄已连接");
    }
    void mode(int mode) {
        ime.close();
        if (mode == 2)
            quickBar.setVisibility(View.GONE);
        touch.mode(mode);
        if (mode != 2)
            mouse.show(mode == 1);
    }
    void expandMouse() {
        if (touch.mode == 2 || touch.gameTap)
            touch.mode(1);
        mouse.show(true);
    }
    void editKeys() {
        quickBar.setVisibility(View.GONE);
        handle.setVisibility(View.GONE);
        touch.beginEdit();
        editBar.setVisibility(View.VISIBLE);
        toast("拖动圆形按键，完成后保存布局");
    }
    void capture() {
        mode(2);
        touch.requestFocusFromTouch();
        touch.requestPointerCapture();
        toast("外接鼠标控制视角，触摸菜单或按返回退出捕获");
    }
    void screens(PcLink pc) {
        new AlertDialog.Builder(this).setItems(pc.screens, (d, i) -> {
            if (link == pc) {
                touch.release();
                touch.reset();
                pc.send("op", "screen", "k", i);
            }
        }).show();
    }
    void smallWindow() {
        try {
            if (!getPackageManager().hasSystemFeature("android.software.picture_in_picture") ||
                !enterPictureInPictureMode(new PictureInPictureParams.Builder().build()))
                toast("无法进入小窗，请检查系统小窗权限");
        } catch (IllegalStateException | SecurityException e) {
            toast("无法进入小窗，请检查系统小窗权限");
        }
    }
    void syncClipboard() {
        syncing = !syncing;
        link.send("op", "sync", "enabled", syncing);
        toast(syncing ? "已开启同步" : "已关闭同步");
        if (syncing)
            clipListener.onPrimaryClipChanged();
    }
    void disconnected(String reason, PcRetry.Disconnect cause) {
        String code = link.offer;
        // A transport failure before login has no new host ID. Keep the original target.
        String host = cause == PcRetry.Disconnect.TRUSTED ? link.host : retryHost;
        int tried = attempts;
        stop(reason);
        if (!cause.mayRetry(tried) || choosing || !resumed || isFinishing())
            return;
        attempts = tried;
        long delay = PcRetry.delayMs(attempts);
        if (delay > 0) {
            int id = scans;
            retryHost = host;
            attempts++;
            message("连接中断，尝试可信重连…");
            showRetry(true);
            root.postDelayed(() -> {
                if (scans != id || link != null)
                    return;
                if (!retryInForeground()) {
                    clearRetry();
                    message("重连已取消，请重新连接");
                    return;
                }
                join(code, true);
            }, delay);
        } else if (attempts > 0) {
            attempts = 0;
            nearby.removeAllViews();
            message("重连失败，请刷新附近电脑");
        }
    }
    void stop(String reason) {
        ime.close();
        clearRetry();
        recording = false;
        syncing = false;
        finishLayout(false);
        hideMenu();
        controls.reset(null);
        deck.hide();
        mouse.hide();
        quickBar.setVisibility(View.GONE);
        touch.mode(0);
        // A file already offered to the picker can be saved after disconnect.
        fileOwner = null;
        if (link != null) {
            link.close();
            link = null;
        }
        stage.setVisibility(View.INVISIBLE);
        showPrivilegeHint();
        getWindow().clearFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        getWindow().getDecorView().setSystemUiVisibility(0);
        message(reason);
    }
    final ClipboardManager.OnPrimaryClipChangedListener clipListener = () -> {
        if (link == null || !syncing || !hasWindowFocus())
            return;
        ClipData data = clipboard.getPrimaryClip();
        if (data == null || data.getItemCount() == 0)
            return;
        CharSequence text = data.getItemAt(0).getText();
        if (text != null && text.length() <= 4096)
            link.send("op", "clip", "text", text.toString());
    };
    void receiveClip(String text) {
        if (!syncing || !hasWindowFocus() || text.length() > 4096)
            return;
        ClipData d = clipboard.getPrimaryClip();
        if (d == null || d.getItemCount() == 0 || !text.equals(d.getItemAt(0).getText()))
            clipboard.setPrimaryClip(ClipData.newPlainText("ClearPhone", text));
    }
    void toggleMic() {
        if (recording) {
            recording = false;
            toast("麦克风已关闭");
            return;
        }
        if (checkSelfPermission(android.Manifest.permission.RECORD_AUDIO) != 0) {
            requestPermissions(new String[] {android.Manifest.permission.RECORD_AUDIO}, 7);
            return;
        }
        PcLink pc = link;
        recording = true;
        new Thread(() -> {
            AudioRecord record = null;
            try {
                int min = AudioRecord.getMinBufferSize(48000, 16, 2);
                record = new AudioRecord(MediaRecorder.AudioSource.MIC, 48000, AudioFormat.CHANNEL_IN_MONO,
                                         AudioFormat.ENCODING_PCM_16BIT, Math.max(9600, min));
                record.startRecording();
                byte[] bytes = new byte[1920];
                while (recording && link == pc) {
                    int n = record.read(bytes, 0, bytes.length);
                    if (n <= 0)
                        break;
                    pc.binary('M', Arrays.copyOf(bytes, n));
                }
            } catch (Exception e) {
                runOnUiThread(() -> toast("麦克风不可用"));
            } finally {
                if (record != null)
                    record.release();
                recording = false;
            }
        }).start();
        toast("麦克风回传已开启");
    }
    @Override
    public void onRequestPermissionsResult(int r, String[] p, int[] g) {
        super.onRequestPermissionsResult(r, p, g);
        if (r == 7 && link != null && link.mic && g.length > 0 && g[0] == 0)
            toggleMic();
    }

    SeekBar sensitivity(LinearLayout column, String title, int value, int min, int max) {
        TextView text = label("", 15);
        column.addView(text);
        SeekBar slider = new SeekBar(this);
        slider.setMin(min);
        slider.setMax(max);
        slider.setOnSeekBarChangeListener(new SeekBar.OnSeekBarChangeListener() {
            public void onProgressChanged(SeekBar b, int n, boolean fromUser) {
                text.setText(title + "  ·  " + n + "%");
            }
            public void onStartTrackingTouch(SeekBar b) {}
            public void onStopTrackingTouch(SeekBar b) {}
        });
        slider.setProgress(value);
        text.setText(title + "  ·  " + slider.getProgress() + "%");
        add(column, slider);
        return slider;
    }
    void inputSettings() {
        LinearLayout fields = column();
        fields.setPadding(d(16), d(8), d(16), d(8));
        SeekBar mouseSpeed = sensitivity(fields, "鼠标灵敏度", touch.mouseSpeed, 25, 250);
        CheckBox boost = box(fields, "移动指针 · 快划加速，慢划精调", mouse.accelerate);
        SeekBar size = sensitivity(fields, "虚拟鼠标大小", mouse.scalePercent, 85, 125);
        SeekBar opacity = sensitivity(fields, "闲置时不透明度", mouse.idlePercent, 35, 100);
        SeekBar look = sensitivity(fields, "游戏视角", touch.lookSpeed, 25, 250);
        CheckBox floating = box(fields, "浮动摇杆 · 左侧落指处作为中心", touch.floatingStick);
        fields.addView(label("虚拟鼠标 · 拖动下方两排任意位置即可移位。点换边切到对侧，点握把调设置。按住左右键滑动可拖拽，不受快划加速影响。上下滑动滚轮，轻点是中键。", 14));
        fields.addView(label("电脑按键 · 多指同时按下可组合按键，快捷键页可连续点选。用 ⇅ 将面板移到屏幕另一端，× 收起。", 14));
        fields.addView(label("画面 · 轻点左击，长按松开右击。相对鼠标下先停住再滑动可拖拽，双指竖滑滚动。", 14));
        fields.addView(label("游戏 · 点菜单可直接点击和拖动游戏界面，点回视角恢复摇杆。空白区滑动转向，轻点不开火。", 14));
        ScrollView scroll = new ScrollView(this);
        scroll.addView(fields);
        new AlertDialog.Builder(this).setTitle("操控设置").setView(scroll)
            .setPositiveButton("保存", (dialog, which) -> {
                touch.mouseSpeed = mouseSpeed.getProgress();
                mouse.accelerate = boost.isChecked();
                mouse.scalePercent = size.getProgress();
                mouse.idlePercent = opacity.getProgress();
                mouse.place();
                touch.lookSpeed = look.getProgress();
                touch.floatingStick = floating.isChecked();
                getPreferences(0).edit().putInt("mouseSpeed", touch.mouseSpeed)
                    .putBoolean("mousePadBoost", mouse.accelerate)
                    .putInt("mouseScale", mouse.scalePercent).putInt("mouseIdle", mouse.idlePercent)
                    .putInt("lookSpeed", touch.lookSpeed).putBoolean("floatingStick", touch.floatingStick).apply();
            })
            .setNegativeButton("取消", null)
            .show();
    }
    void mapping() {
        EditText editor = new EditText(this);
        editor.setText(touch.mapping);
        editor.setMinLines(5);
        new AlertDialog.Builder(this)
            .setTitle("游戏键位 · 每行填 键名 X% Y%")
            .setMessage("A–Z、0–9、F1–F12、SPACE、SHIFT、CTRL、ALT、TAB、ESC、ENTER、UP、DOWN、LEFT、RIGHT。鼠标左、右、中键用 LMB、RMB、MMB。")
            .setView(editor)
            .setPositiveButton("保存", (d, i) -> saveMap(editor.getText().toString()))
            .setNegativeButton("导入", (d, i) -> choose(4, false, ""))
            .setNeutralButton("导出已保存", (d, i) -> choose(5, true, "ClearPhone.txt"))
            .show();
    }
    void saveMap(String data) {
        if (!touch.load(data)) {
            toast("无效配置，保留原映射");
            return;
        }
        getPreferences(0).edit().putString("mapping", data).apply();
        toast("映射已保存");
    }
    boolean choose(int id, boolean create, String title) {
        if (choosing)
            return false;
        // Opening a picker ends a pending retry even if the user returns before
        // its deadline. An established link may still have a nonzero retry count.
        if (link == null && attempts > 0)
            stop("重连已取消，请重新连接");
        choosing = true;
        Intent intent = new Intent(create ? Intent.ACTION_CREATE_DOCUMENT : Intent.ACTION_OPEN_DOCUMENT);
        intent.setType(id >= 4 ? "text/plain" : "application/octet-stream");
        if (!create)
            intent.setType("*/*");
        intent.addCategory(Intent.CATEGORY_OPENABLE);
        if (create)
            intent.putExtra(Intent.EXTRA_TITLE, title);
        try {
            startActivityForResult(intent, id);
            return true;
        } catch (RuntimeException e) {
            choosing = false;
            toast(e instanceof ActivityNotFoundException ? "没有文件选择器" : "无法打开文件选择器");
            return false;
        }
    }
    boolean fileBusy() {
        return choosing || pending != null;
    }
    void receiveFile(PcLink owner, PcFileReceiver.Transfer transfer) {
        // A local picker may have opened while the file was arriving.
        if (fileBusy() || !resumed || isFinishing()) {
            owner.fileStatus(transfer.id, "busy");
            return;
        }
        pending = transfer;
        fileOwner = owner;
        if (choose(3, true, transfer.name.replaceAll("[^\\p{L}0-9._ -]", "_")))
            owner.fileStatus(transfer.id, "received");
        else
            finishReceipt(transfer, "failed");
    }
    private void finishReceipt(PcFileReceiver.Transfer transfer, String state) {
        if (pending != transfer)
            return;
        PcLink owner = fileOwner;
        fileOwner = null;
        saving = false;
        pending = null;
        // A document chosen after disconnect can still be saved locally.
        if (owner != null && owner == link)
            owner.fileStatus(transfer.id, state);
    }
    private void saveReceived(int result, Intent data) {
        PcFileReceiver.Transfer transfer = pending;
        if (transfer == null || saving)
            return;
        choosing = false;
        if (result != RESULT_OK) {
            finishReceipt(transfer, "cancelled");
            return;
        }
        Uri uri = data == null ? null : data.getData();
        if (uri == null) {
            finishReceipt(transfer, "failed");
            toast("没有可用的保存位置，请在电脑上重发");
            return;
        }
        saving = true;
        new Thread(() -> {
            boolean saved = false;
            try (OutputStream out = getContentResolver().openOutputStream(uri, "wt")) {
                if (out == null)
                    throw new IOException("没有可用的输出流");
                out.write(transfer.data);
                saved = true;
            } catch (IOException | RuntimeException error) {
                // Closing the stream may itself report a provider failure.
                saved = false;
            }
            boolean success = saved;
            runOnUiThread(() -> {
                if (pending != transfer)
                    return;
                finishReceipt(transfer, success ? "saved" : "failed");
                toast(success ? "已保存" : "保存失败，请在电脑上重发");
            });
        }, "pc-file-save").start();
    }
    @Override
    protected void onActivityResult(int id, int result, Intent data) {
        super.onActivityResult(id, result, data);
        if (id == 3) {
            saveReceived(result, data);
            return;
        }
        choosing = false;
        if (result != RESULT_OK || data == null)
            return;
        if (id == 1) {
            join(data.getStringExtra(PairScanActivity.DATA));
            return;
        }
        Uri uri = data.getData();
        PcLink pc = link;
        new Thread(() -> {
            try {
                if (id == 5) {
                    try (OutputStream out = getContentResolver().openOutputStream(uri, "wt")) {
                        out.write(touch.mapping.getBytes(StandardCharsets.UTF_8));
                    }
                } else {
                    ByteArrayOutputStream buffer = new ByteArrayOutputStream();
                    try (InputStream in = getContentResolver().openInputStream(uri)) {
                        byte[] block = new byte[32768];
                        int count;
                        while ((count = in.read(block)) != -1) {
                            if (buffer.size() + count > (id == 4 ? 4096 : PcLink.MAX))
                                throw new IOException();
                            buffer.write(block, 0, count);
                        }
                    }
                    if (id == 4) {
                        String map = buffer.toString("UTF-8");
                        runOnUiThread(() -> saveMap(map));
                        return;
                    }
                    if (buffer.size() == 0 || pc == null || !pc.control)
                        throw new IOException();
                    pc.upload(buffer.toByteArray());
                }
                runOnUiThread(() -> toast(id == 2 ? "文件已排队发送" : "已保存"));
            } catch (Exception e) {
                runOnUiThread(() -> toast("文件操作失败，传输上限 16 MiB"));
            }
        }).start();
    }
    @Override
    public void onPictureInPictureModeChanged(boolean small, Configuration config) {
        super.onPictureInPictureModeChanged(small, config);
        ime.close();
        finishLayout(false);
        quickBar.setVisibility(View.GONE);
        hideMenu();
        deck.hide();
        handle.setVisibility(small ? View.GONE : View.VISIBLE);
        showPrivilegeHint();
        updateGameSwitch();
        touch.release();
        if (small)
            mouse.hide();
        else
            mouse.show(mouse.expanded);
        if (small) {
            recording = false;
            stats.setVisibility(View.GONE);
        }
    }
    @Override
    public void onBackPressed() {
        if (ime.active())
            ime.close();
        else if (touch.hasPointerCapture())
            touch.release();
        else if (touch.editing)
            finishLayout(false);
        else if (deckOpen())
            closeKeys();
        else if (menu.isShown())
            controls.back();
        else if (touch.gameTap)
            toggleGameTap();
        else if (stage.isShown()) {
            stop("已断开");
            scan();
        } else
            super.onBackPressed();
    }
    @Override
    public boolean dispatchKeyEvent(KeyEvent e) {
        if (ime != null && ime.editComposition(e))
            return true;
        if (link != null && link.control && touch.key(e))
            return true;
        return super.dispatchKeyEvent(e);
    }
    private final Rect overlayRect = new Rect();
    private boolean hit(View view, MotionEvent e) {
        return view != null && view.isShown() && view.getGlobalVisibleRect(overlayRect) &&
               overlayRect.contains((int)e.getRawX(), (int)e.getRawY());
    }
    boolean overControls(MotionEvent e) {
        return hit(handle, e) || hit(gameSwitch, e) || hit(mouse, e) || hit(quickBar, e) ||
               hit(deck, e) || hit(editBar, e);
    }
    @Override
    public boolean dispatchGenericMotionEvent(MotionEvent e) {
        return link != null && link.control && touch.motion(e) || super.dispatchGenericMotionEvent(e);
    }
    @Override
    public void onWindowFocusChanged(boolean focus) {
        super.onWindowFocusChanged(focus);
        if (!focus && touch != null) {
            if (ime != null)
                ime.close();
            touch.release();
        }
    }
    @Override
    protected void onResume() {
        super.onResume();
        resumed = true;
        if (link != null)
            immersive();
    }
    @Override
    protected void onPause() {
        resumed = false;
        recording = false;
        ime.close();
        touch.release();
        super.onPause();
    }
    @Override
    protected void onStop() {
        if ((!choosing && !isInPictureInPictureMode()) ||
            getSystemService(KeyguardManager.class).isKeyguardLocked())
            stop("已停止后台连接");
        super.onStop();
    }
    @Override
    protected void onDestroy() {
        unregisterReceiver(screenOff);
        stop("");
        pending = null;
        clipboard.removePrimaryClipChangedListener(clipListener);
        super.onDestroy();
    }
}
