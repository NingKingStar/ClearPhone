package net.clearphone.mirror;

import android.graphics.*;
import android.view.*;
import java.util.*;

final class PcTouch extends View {
    final PcActivity ui;
    final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Path pointer = new Path();
    private long followUntil;
    int width = 16, height = 9, mode;
    boolean gameTap;
    float zoom = 1, panX, panY, lastX, lastY, span;
    private boolean tracking, multi, moved, drag, scrolling, pinching, usingButton, canTapPair;
    private float startSpan, focusX, focusY, remainderX, remainderY;
    private long fingerDown;
    private static final int HOLD_MS = 380;
    int mouseSpeed, lookSpeed;
    boolean floatingStick;
    float baseX, baseY, thumbX, thumbY;
    int stick = -1, look = -1, buttons;
    int lx, ly, rx, ry, lt, rt;
    final Map<Integer, Integer> pressed = new HashMap<>();
    final Set<Integer> directions = new HashSet<>();
    final Map<String, PointF> mappingPoints = new LinkedHashMap<>();
    private final Map<String, Integer> bindings = new LinkedHashMap<>();
    private final Map<Integer, Integer> physicalKeys = new HashMap<>();
    private static final String[] NAMES = {"LMB", "RMB", "MMB", "SPACE", "SHIFT", "CTRL", "ALT",
                                           "TAB", "ESC", "ENTER", "UP", "DOWN", "LEFT", "RIGHT"};
    private static final int[] CODES = {-1, -2, -3, 32, 16, 17, 18, 9, 27, 13, 38, 40, 37, 39};
    String mapping;
    PcTouch(PcActivity a) {
        super(a);
        ui = a;
        setFocusable(true);
        pointer.moveTo(0, 0);
        pointer.lineTo(1, 20);
        pointer.lineTo(6, 15);
        pointer.lineTo(10, 24);
        pointer.lineTo(14, 22);
        pointer.lineTo(10, 13);
        pointer.lineTo(17, 13);
        pointer.close();
        android.content.SharedPreferences p = a.getPreferences(0);
        mouseSpeed = p.getInt("mouseSpeed", 100);
        lookSpeed = p.getInt("lookSpeed", 100);
        floatingStick = p.getBoolean("floatingStick", false);
        load(p.getString("mapping", DEFAULT_MAPPING));
    }
    static final String DEFAULT_MAPPING = "SPACE 74 82\nE 57 76\nR 68 23\nLMB 91 71\nRMB 12 19";
    private static int binding(String name) {
        if (name.matches("[A-Z0-9]"))
            return name.charAt(0);
        if (name.matches("F([1-9]|1[0-2])"))
            return 111 + Integer.parseInt(name.substring(1));
        for (int i = 0; i < NAMES.length; i++)
            if (name.equals(NAMES[i]))
                return CODES[i];
        return 0;
    }
    boolean load(String text) {
        if (text.length() > 4096)
            return false;
        Map<String, PointF> map = new LinkedHashMap<>();
        Map<String, Integer> codes = new LinkedHashMap<>();
        try {
            for (String row : text.trim().split("\\r?\\n")) {
                String[] p = row.trim().split("\\s+");
                if (p.length != 3 || binding(p[0]) == 0 || map.containsKey(p[0]))
                    return false;
                int x = Integer.parseInt(p[1]), y = Integer.parseInt(p[2]);
                if (x < 1 || x > 99 || y < 1 || y > 99 || map.size() >= 24)
                    return false;
                map.put(p[0], new PointF(x * .01f, y * .01f));
                codes.put(p[0], binding(p[0]));
            }
        } catch (NumberFormatException ex) {
            return false;
        }
        mapping = text;
        mappingPoints.clear();
        mappingPoints.putAll(map);
        bindings.clear();
        bindings.putAll(codes);
        invalidate();
        return true;
    }
    void send(Object... fields) {
        if (ui.link != null && ui.link.control)
            ui.link.send(fields);
    }
    void key(int k, boolean down) {
        if (k < 0)
            button(-1 - k, down);
        else
            send("op", "key", "k", k, "down", down);
    }
    void button(int k, boolean down) {
        if (down && ui.ime != null)
            ui.ime.pointerDown();
        send("op", "button", "k", k, "down", down);
    }
    void combo(int[] codes) {
        for (int k : codes)
            if (!held(k))
                key(k, true);
        for (int i = codes.length - 1; i >= 0; i--)
            if (!held(codes[i]))
                key(codes[i], false);
    }
    void click(int b) {
        if (!held(-1 - b)) {
            button(b, true);
            button(b, false);
        }
    }
    void quick(int code, boolean down) {
        auxiliary(-1000 - code, code, down);
    }
    void panelKey(int code, boolean down) {
        auxiliary(-3000 - code, code, down);
    }
    void mouseKey(int part, int code, boolean down) {
        auxiliary(-2000 - part, code, down);
    }
    boolean mouseHeld() {
        return held(-1) || held(-2) || held(-3);
    }
    private void auxiliary(int source, int code, boolean down) {
        if (ui.link == null || !ui.link.control || editing || ui.isInPictureInPictureMode())
            return;
        // If the finger was placed first, target its location before the button goes down.
        if (down && code < 0 && mode == 0 && tracking && !multi && !moved && !usingButton &&
            !absolute(downX, downY, -1 - code))
            return;
        physical(source, code, down, false);
        if (tracking && code < 0)
            usingButton = true;
    }
    void release() {
        if (hasPointerCapture())
            releasePointerCapture();
        send("op", "release");
        stick = look = -1;
        tracking = multi = drag = false;
        followUntil = 0;
        remainderX = remainderY = 0;
        buttons = lx = ly = rx = ry = lt = rt = 0;
        pressed.clear();
        directions.clear();
        physicalKeys.clear();
        if (ui.deck != null)
            ui.deck.clearHeld();
        if (ui.mouse != null)
            ui.mouse.clearTouches();
        for (int i = 0; ui.quickBar != null && i < ui.quickBar.getChildCount(); i++)
            ui.quickBar.getChildAt(i).setPressed(false);
        invalidate();
    }
    void mode(int m) {
        mode(m, false);
    }
    void toggleGameTap() {
        // Use the normal absolute touch path, including letterboxing and drag cleanup.
        if (mode == 2)
            mode(0, true);
        else if (gameTap)
            mode(2);
    }
    private void mode(int m, boolean temporary) {
        release();
        mode = m;
        gameTap = temporary;
        if (m == 2 || gameTap)
            ui.mouse.hide();
        ui.updateGameSwitch();
        // Relative two-finger scrolling starts at 1x even after direct pinch zoom.
        reset();
        invalidate();
    }
    void reset() {
        zoom = 1;
        panX = panY = 0;
        layoutVideo();
    }
    static float clamp(float x, float bound) {
        return Math.max(-bound, Math.min(bound, x));
    }
    void layoutVideo() {
        if (getWidth() == 0 || getHeight() == 0)
            return;
        float s = Math.min((float)getWidth() / width, (float)getHeight() / height);
        View v = ui.video;
        int w = Math.round(width * s), h = Math.round(height * s);
        ViewGroup.LayoutParams params = v.getLayoutParams();
        if (params.width != w || params.height != h) {
            params.width = w;
            params.height = h;
            v.setLayoutParams(params);
        }
        panX = clamp(panX, Math.max(0, (w * zoom - getWidth()) / 2));
        panY = clamp(panY, Math.max(0, (h * zoom - getHeight()) / 2));
        v.setScaleX(zoom);
        v.setScaleY(zoom);
        v.setTranslationX(panX);
        v.setTranslationY(panY);
        invalidate();
    }
    void absolute(float x, float y) {
        absolute(x, y, -1);
    }
    private boolean insideVideo(float x, float y) {
        return ui.video.getWidth() > 0 && ui.video.getHeight() > 0 &&
               Math.abs(x - getWidth() * .5f - panX) <= ui.video.getWidth() * zoom * .5f &&
               Math.abs(y - getHeight() * .5f - panY) <= ui.video.getHeight() * zoom * .5f;
    }
    private boolean absolute(float x, float y, int forButton) {
        if (ui.video.getWidth() == 0 || ui.video.getHeight() == 0)
            return false;
        float u = (x - getWidth() * .5f - panX) / (ui.video.getWidth() * zoom) + .5f;
        float v = (y - getHeight() * .5f - panY) / (ui.video.getHeight() * zoom) + .5f;
        u = Math.min(1, Math.max(0, u));
        v = Math.min(1, Math.max(0, v));
        if (forButton >= 0)
            send("op", "move", "x", u, "y", v, "forButton", forButton);
        else
            send("op", "move", "x", u, "y", v);
        return true;
    }
    void relative(float x, float y) {
        float scale = (mode == 2 ? lookSpeed : mouseSpeed) / 100f;
        remainderX += x * scale;
        remainderY += y * scale;
        int dx = Math.round(remainderX), dy = Math.round(remainderY);
        if (dx != 0 || dy != 0) {
            if (mode != 2 && zoom > 1)
                followUntil = android.os.SystemClock.uptimeMillis() + 250;
            remainderX -= dx;
            remainderY -= dy;
            send("op", "move", "relative", true, "x", dx, "y", dy);
        }
    }
    @Override
    public boolean onTouchEvent(MotionEvent e) {
        if (ui.link == null || ui.isInPictureInPictureMode())
            return true;
        int a = e.getActionMasked();
        if (a == MotionEvent.ACTION_CANCEL ||
            (a == MotionEvent.ACTION_UP && (e.getFlags() & MotionEvent.FLAG_CANCELED) != 0)) {
            release();
            return true;
        }
        if (!editing && e.isFromSource(InputDevice.SOURCE_MOUSE))
            return motion(e);
        if (a == MotionEvent.ACTION_DOWN)
            tracking = true;
        if (!tracking)
            return true; // Lost focus, resized or changed mode mid-gesture.
        if (a == MotionEvent.ACTION_UP)
            tracking = false;
        if (editing)
            return edit(e);
        if (mode == 2)
            return game(e);
        if (e.getPointerCount() > 1)
            return twoFingers(e);

        float x = e.getX(), y = e.getY();
        if (a == MotionEvent.ACTION_DOWN) {
            multi = drag = moved = false;
            // Split events can retain the down time of a finger on the shortcut bar.
            fingerDown = e.getEventTime();
            usingButton = mouseHeld();
            downX = lastX = x;
            downY = lastY = y;
            // Do not clamp a letterbox tap to a destructive edge click.
            if (mode == 0 && !insideVideo(x, y))
                multi = true;
            return true;
        }
        if (multi)
            return true;

        boolean held = e.getEventTime() - fingerDown >= HOLD_MS;
        if (!moved && Math.hypot(x - downX, y - downY) > (usingButton ? 0 : ui.d(mode == 0 ? 5 : 2))) {
            moved = true;
            // Decide once, when leaving the tap area. A long swipe stays a move.
            if (!usingButton && (mode == 0 || held)) {
                drag = mode != 0 || absolute(downX, downY, 0);
                if (drag)
                    physical(-100, -1, true, false);
            }
        }
        if (moved && (x != lastX || y != lastY)) {
            if (mode == 0)
                absolute(x, y);
            else
                relative(x - lastX, y - lastY);
            lastX = x;
            lastY = y;
        }
        if (a == MotionEvent.ACTION_UP) {
            if (drag)
                physical(-100, -1, false, false);
            else if (!moved && !usingButton) {
                int button = held ? 1 : 0;
                if (mode != 0 || absolute(downX, downY, button))
                    click(button);
            }
        }
        return true;
    }
    private float downX, downY;
    private boolean twoFingers(MotionEvent e) {
        int a = e.getActionMasked();
        float x = (e.getX() + e.getX(1)) / 2, y = (e.getY() + e.getY(1)) / 2;
        float distance = (float)Math.hypot(e.getX() - e.getX(1), e.getY() - e.getY(1));
        if (a == MotionEvent.ACTION_POINTER_DOWN && e.getPointerCount() == 2) {
            followUntil = 0;
            if (drag)
                physical(-100, -1, false, false);
            drag = false;
            canTapPair = !multi && !moved && !usingButton;
            multi = true;
            scrolling = pinching = false;
            focusX = lastX = x;
            focusY = lastY = y;
            startSpan = span = Math.max(1, distance);
        } else if (e.getPointerCount() > 2) {
            span = 0; // Wait for a new pair rather than jumping to different pointer IDs.
        } else if (span > 0 && a == MotionEvent.ACTION_POINTER_UP) {
            if (mode == 1 && canTapPair && !scrolling && !pinching && !usingButton &&
                (e.getFlags() & MotionEvent.FLAG_CANCELED) == 0 && e.getEventTime() - fingerDown < 250)
                click(1);
            span = 0;
        } else if (span > 0 && a == MotionEvent.ACTION_MOVE) {
            if (!scrolling && !pinching) {
                float stretch = Math.abs(distance - startSpan);
                float travel = (float)Math.hypot(x - focusX, y - focusY);
                if (Math.max(stretch, travel) < ui.d(5))
                    return true;
                // Classify from cumulative displacement, then lock until lift.
                scrolling = mode == 1 && zoom == 1 && travel > stretch;
                pinching = !scrolling;
            }
            if (scrolling) {
                int delta = Math.round((y - lastY) * 4);
                if (delta != 0)
                    send("op", "scroll", "k", delta);
            } else {
                // Keep the same desktop point beneath the moving midpoint.
                float old = zoom;
                zoom = Math.max(1, Math.min(5, old * distance / span));
                panX = x - getWidth() / 2f - (lastX - getWidth() / 2f - panX) * zoom / old;
                panY = y - getHeight() / 2f - (lastY - getHeight() / 2f - panY) * zoom / old;
                layoutVideo();
            }
            span = Math.max(1, distance);
            lastX = x;
            lastY = y;
        }
        return true;
    }
    // Several fingers, the stick and the physical keyboard can share a key.
    private boolean held(int k) {
        return pressed.containsValue(k) || directions.contains(k) || physicalKeys.containsValue(k);
    }
    private void direction(int k, boolean on) {
        if ((on ? directions.add(k) : directions.remove(k)) && !pressed.containsValue(k) &&
            !physicalKeys.containsValue(k))
            key(k, on);
    }
    private String hit(float x, float y) {
        double closest = ui.d(32);
        String name = null;
        for (Map.Entry<String, PointF> entry : mappingPoints.entrySet()) {
            PointF p = entry.getValue();
            double d = Math.hypot(x - p.x * getWidth(), y - p.y * getHeight());
            if (d < closest) {
                closest = d;
                name = entry.getKey();
            }
        }
        return name;
    }

    boolean editing;
    private String selected;
    void beginEdit() {
        mode(2);
        editing = true;
        selected = null;
        invalidate();
    }
    void endEdit(boolean save) {
        if (!editing)
            return;
        editing = false;
        selected = null;
        release();
        if (!save) {
            load(mapping);
            return;
        }
        StringBuilder result = new StringBuilder();
        for (Map.Entry<String, PointF> entry : mappingPoints.entrySet()) {
            PointF p = entry.getValue();
            if (result.length() > 0)
                result.append('\n');
            result.append(entry.getKey()).append(' ').append(Math.round(100 * p.x)).append(' ')
                .append(Math.round(100 * p.y));
        }
        ui.saveMap(result.toString());
    }
    private boolean edit(MotionEvent e) {
        int a = e.getActionMasked();
        if (a == MotionEvent.ACTION_DOWN)
            selected = hit(e.getX(), e.getY());
        if (e.getPointerCount() > 1)
            selected = null;
        if (selected != null && (a == MotionEvent.ACTION_MOVE || a == MotionEvent.ACTION_UP)) {
            float edge = ui.d(26);
            mappingPoints.get(selected).set(
                Math.max(edge, Math.min(getWidth() - edge, e.getX())) / getWidth(),
                Math.max(edge, Math.min(getHeight() - edge, e.getY())) / getHeight());
        }
        if (a == MotionEvent.ACTION_UP)
            selected = null;
        invalidate();
        return true;
    }
    boolean game(MotionEvent e) {
        int a = e.getActionMasked(), index = e.getActionIndex(), id = e.getPointerId(index);
        float x = e.getX(index), y = e.getY(index);
        if (a == MotionEvent.ACTION_DOWN || a == MotionEvent.ACTION_POINTER_DOWN) {
            String name = hit(x, y);
            if (name != null) {
                int k = bindings.get(name);
                if (!held(k))
                    key(k, true);
                pressed.put(id, k);
                invalidate();
                return true;
            }
            if (x < getWidth() * .36f && stick < 0) {
                stick = id;
                baseX = floatingStick ? x : getWidth() * .18f;
                baseY = floatingStick ? y : getHeight() * .72f;
            } else if (look < 0) {
                look = id;
                lastX = x;
                lastY = y;
            }
        }
        if (a == MotionEvent.ACTION_UP || a == MotionEvent.ACTION_POINTER_UP) {
            Integer k = pressed.remove(id);
            if (k != null && !held(k))
                key(k, false);
            if (id == stick) {
                stick = -1;
                for (int v : new HashSet<>(directions))
                    direction(v, false);
            }
            if (id == look) {
                relative(x - lastX, y - lastY);
                look = -1;
            }
            invalidate();
        }
        for (int i = 0; i < e.getPointerCount(); i++) {
            if (e.getPointerId(i) == look) {
                relative(e.getX(i) - lastX, e.getY(i) - lastY);
                lastX = e.getX(i);
                lastY = e.getY(i);
            }
            if (e.getPointerId(i) == stick) {
                float dx = e.getX(i) - baseX, dy = e.getY(i) - baseY;
                direction(65, dx < -ui.d(12));
                direction(68, dx > ui.d(12));
                direction(87, dy < -ui.d(12));
                direction(83, dy > ui.d(12));
                float scale = ui.d(42) / Math.max(ui.d(42), (float)Math.hypot(dx, dy));
                thumbX = baseX + scale * dx;
                thumbY = baseY + scale * dy;
                invalidate();
            }
        }
        return true;
    }
    void circle(Canvas c, float x, float y, float r, String title, boolean active) {
        paint.setColor(active ? 0xEAF6F7FA : 0x8E21252F);
        c.drawCircle(x, y, r, paint);
        paint.setStyle(Paint.Style.STROKE);
        paint.setStrokeWidth(ui.d(1));
        paint.setColor(active ? 0xFFFFFFFF : 0x99F6F7FA);
        c.drawCircle(x, y, r, paint);
        paint.setStyle(Paint.Style.FILL);
        paint.setColor(active ? PlatinumUi.INK : Color.WHITE);
        paint.setTextSize(ui.d(13));
        paint.setTextAlign(Paint.Align.CENTER);
        c.drawText(title, x, y + ui.d(4), paint);
    }
    float cursorX = -1, cursorY = -1;
    void cursor(float x, float y) {
        cursorX = x;
        cursorY = y;
        if (x >= 0 && x <= 1 && y >= 0 && y <= 1 && zoom > 1 &&
            android.os.SystemClock.uptimeMillis() < followUntil) {
            // Follow remote movement near the edges, leaving manual panning untouched.
            float cx = (x - .5f) * ui.video.getWidth() * zoom + panX;
            float cy = (y - .5f) * ui.video.getHeight() * zoom + panY;
            panX += clamp(cx, Math.max(0, getWidth() * .5f - ui.d(28))) - cx;
            panY += clamp(cy, Math.max(0, getHeight() * .5f - ui.d(28))) - cy;
            layoutVideo();
        }
        invalidate();
    }
    @Override
    protected void onDraw(Canvas c) {
        if (cursorX >= 0 && cursorY >= 0 && cursorX <= 1 && cursorY <= 1) {
            float x = (cursorX - .5f) * ui.video.getWidth() * zoom + panX + getWidth() * .5f;
            float y = (cursorY - .5f) * ui.video.getHeight() * zoom + panY + getHeight() * .5f;
            if (mode == 2) {
                paint.setColor(Color.BLACK);
                c.drawCircle(x, y, ui.d(5), paint);
                paint.setColor(Color.WHITE);
                c.drawCircle(x, y, ui.d(3), paint);
            } else {
                c.save();
                c.translate(x, y);
                float density = getResources().getDisplayMetrics().density;
                c.scale(density, density);
                paint.setStyle(Paint.Style.STROKE);
                paint.setStrokeJoin(Paint.Join.ROUND);
                paint.setStrokeWidth(2.6f);
                paint.setColor(Color.WHITE);
                c.drawPath(pointer, paint);
                paint.setStyle(Paint.Style.FILL);
                paint.setColor(mouseHeld() ? 0xffa16c23 : PlatinumUi.GRAPHITE);
                c.drawPath(pointer, paint);
                c.restore();
            }
        }
        if (mode != 2 || ui.isInPictureInPictureMode())
            return;
        if (stick < 0)
            circle(c, getWidth() * .18f, getHeight() * .72f, ui.d(62), "WASD", false);
        else {
            circle(c, baseX, baseY, ui.d(62), "", false);
            circle(c, thumbX, thumbY, ui.d(20), "", true);
        }
        for (Map.Entry<String, PointF> e : mappingPoints.entrySet()) {
            String key = e.getKey();
            String label = editing ? key : key.equals("LMB") ? "左键" : key.equals("RMB") ? "右键" : key;
            circle(c, e.getValue().x * getWidth(), e.getValue().y * getHeight(), ui.d(30), label,
                   editing ? key.equals(selected) : held(bindings.get(key)));
        }
    }
    void pad() {
        send("op", "pad", "buttons", buttons, "lx", lx, "ly", ly, "rx", rx, "ry", ry, "lt", lt, "rt", rt);
    }
    @Override
    public boolean onCapturedPointerEvent(MotionEvent e) {
        if (ui.link == null || !ui.link.control || mode != 2 || editing || !hasPointerCapture())
            return false;
        if (e.getActionMasked() == MotionEvent.ACTION_MOVE) {
            for (int i = 0; i < e.getHistorySize(); i++)
                relative(e.getHistoricalX(i), e.getHistoricalY(i));
            relative(e.getX(), e.getY());
            return true;
        }
        return mouseButton(e, true);
    }
    @Override
    public void onPointerCaptureChange(boolean captured) {
        super.onPointerCaptureChange(captured);
        if (!captured)
            release();
        else if (mode != 2 || editing || ui.link == null || !ui.link.control)
            releasePointerCapture();
    }
    boolean motion(MotionEvent e) {
        if (editing || ui.isInPictureInPictureMode() || ui.menu.isShown())
            return false;
        if (e.isFromSource(InputDevice.SOURCE_JOYSTICK)) {
            if (!ui.link.pad)
                return false;
            lx = (int)(32767 * e.getAxisValue(0));
            ly = (int)(-32767 * e.getAxisValue(1));
            rx = (int)(32767 * e.getAxisValue(11));
            ry = (int)(-32767 * e.getAxisValue(14));
            lt = (int)(255 * e.getAxisValue(17));
            rt = (int)(255 * e.getAxisValue(18));
            float x = e.getAxisValue(15), y = e.getAxisValue(16);
            buttons = (buttons & ~15) | (y < 0 ? 1 : y > 0 ? 2 : 0) | (x < 0 ? 4 : x > 0 ? 8 : 0);
            pad();
            return true;
        }
        if (!e.isFromSource(InputDevice.SOURCE_MOUSE))
            return false;
        // Android dispatches mouse buttons and scrolling separately from touch.
        // A desktop press must still receive its release after crossing a panel.
        int action = e.getActionMasked();
        if (action != MotionEvent.ACTION_CANCEL &&
            !(action == MotionEvent.ACTION_BUTTON_RELEASE && physicalKeys.containsKey(-e.getActionButton())) &&
            ui.overControls(e))
            return false;
        if (!mouseButton(e, false))
            absolute(e.getX(), e.getY());
        return true;
    }
    private boolean mouseButton(MotionEvent e, boolean captured) {
        switch (e.getActionMasked()) {
        case MotionEvent.ACTION_CANCEL:
            release();
            break;
        case MotionEvent.ACTION_SCROLL:
            send("op", "scroll", "k", (int)(120 * e.getAxisValue(9)));
            break;
        case MotionEvent.ACTION_BUTTON_PRESS:
        case MotionEvent.ACTION_BUTTON_RELEASE:
            int b = e.getActionButton();
            if (b == MotionEvent.BUTTON_PRIMARY || b == MotionEvent.BUTTON_SECONDARY ||
                b == MotionEvent.BUTTON_TERTIARY) {
                int index = b == 1 ? 0 : b == 2 ? 1 : 2;
                boolean down = e.getActionMasked() == MotionEvent.ACTION_BUTTON_PRESS;
                if (down && !captured && !held(-1 - index) &&
                    (!insideVideo(e.getX(), e.getY()) || !absolute(e.getX(), e.getY(), index)))
                    return true;
                physical(-b, -1 - index, down, false);
            }
            break;
        default:
            return false;
        }
        return true;
    }
    boolean key(KeyEvent event) {
        if (editing || ui.isInPictureInPictureMode() || ui.menu.isShown())
            return false;
        int k = event.getKeyCode();
        boolean down = event.getAction() == 0;
        if (event.isFromSource(InputDevice.SOURCE_GAMEPAD)) {
            if (!ui.link.pad)
                return false;
            int[] codes = {19, 20, 21, 22, 108, 109, 106, 107, 102, 103, 0, 0, 96, 97, 99, 100};
            for (int i = 0; i < codes.length; i++)
                if (k != 0 && k == codes[i]) {
                    if (down)
                        buttons |= 1 << i;
                    else
                        buttons &= ~(1 << i);
                    pad();
                    return true;
                }
            return false;
        }
        if (k >= 29 && k <= 54)
            k += 36;
        else if (k >= 7 && k <= 16)
            k += 41;
        else if (k >= 131 && k <= 142)
            k -= 19;
        else {
            int[] from = {19, 20,  21,  22, 61, 62, 66, 67, 111, 112, 113, 114, 57, 58, 59,
                          60, 117, 118, 68, 69, 70, 71, 72, 73,  74,  75,  76,  55, 56};
            int[] to = {38, 40, 37, 39,  9,   32,  13,  8,   27,  46,  17,  17,  18,  18, 16,
                        16, 91, 92, 192, 189, 187, 219, 221, 220, 186, 222, 191, 188, 190};
            int i = 0;
            while (i < from.length && from[i] != k)
                i++;
            if (i == from.length)
                return false;
            k = to[i];
        }
        physical(event.getKeyCode(), k, down, event.getRepeatCount() > 0);
        return true;
    }
    private void physical(int source, int k, boolean down, boolean repeat) {
        if (down) {
            if (repeat && !physicalKeys.containsKey(source))
                return; // Ignore repeats after a mode change or focus loss.
            if (!held(k) || repeat)
                key(k, true);
            physicalKeys.put(source, k);
        } else if (physicalKeys.remove(source) != null && !held(k))
            key(k, false);
        if (mode == 2 || k < 0)
            invalidate();
    }
}
