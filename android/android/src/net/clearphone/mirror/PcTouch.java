package net.clearphone.mirror;

import android.graphics.*;
import android.view.*;
import java.util.*;

final class PcTouch extends View {
    final PcActivity ui;
    final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
    int width = 16, height = 9, mode;
    float zoom = 1, panX, panY, lastX, lastY, span;
    boolean multi, drag;
    int stick = -1, look = -1, buttons;
    int lx, ly, rx, ry, lt, rt;
    final Map<Integer, Integer> pressed = new HashMap<>();
    final Set<Integer> directions = new HashSet<>();
    final Map<String, PointF> mappingPoints = new LinkedHashMap<>();
    String mapping;
    PcTouch(PcActivity a) {
        super(a);
        ui = a;
        setFocusable(true);
        load(a.getPreferences(0).getString("mapping", "SPACE 82 73\nE 91 54\nR 74 55"));
    }
    boolean load(String text) {
        if (text.length() > 4096)
            return false;
        Map<String, PointF> map = new LinkedHashMap<>();
        try {
            for (String row : text.trim().split("\\r?\\n")) {
                String[] p = row.trim().split("\\s+");
                if (p.length != 3 || !p[0].matches("SPACE|[A-Z0-9]") || map.containsKey(p[0]))
                    return false;
                int x = Integer.parseInt(p[1]), y = Integer.parseInt(p[2]);
                if (x < 1 || x > 99 || y < 1 || y > 99 || map.size() >= 24)
                    return false;
                map.put(p[0], new PointF(x * .01f, y * .01f));
            }
        } catch (NumberFormatException ex) {
            return false;
        }
        mapping = text;
        mappingPoints.clear();
        mappingPoints.putAll(map);
        invalidate();
        return true;
    }
    void send(Object... fields) {
        if (ui.link != null && ui.link.control)
            ui.link.send(fields);
    }
    void key(int k, boolean down) {
        send("op", "key", "k", k, "down", down);
    }
    void button(int k, boolean down) {
        send("op", "button", "k", k, "down", down);
    }
    void combo(int[] codes) {
        for (int k : codes)
            key(k, true);
        for (int i = codes.length - 1; i >= 0; i--)
            key(codes[i], false);
    }
    void click(int b) {
        button(b, true);
        button(b, false);
    }
    void release() {
        send("op", "release");
        stick = look = -1;
        multi = drag = false;
        buttons = lx = ly = rx = ry = lt = rt = 0;
        pressed.clear();
        directions.clear();
        invalidate();
    }
    void mode(int m) {
        release();
        mode = m;
        reset();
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
    }
    void absolute(float x, float y) {
        float u = (x - getWidth() * .5f - panX) / (ui.video.getWidth() * zoom) + .5f;
        float v = (y - getHeight() * .5f - panY) / (ui.video.getHeight() * zoom) + .5f;
        send("op", "move", "x", Math.min(1, Math.max(0, u)), "y", Math.min(1, Math.max(0, v)));
    }
    void relative(float x, float y) {
        send("op", "move", "relative", true, "x", x, "y", y);
    }
    @Override
    public boolean onTouchEvent(MotionEvent e) {
        if (ui.link == null || ui.isInPictureInPictureMode())
            return true;
        int a = e.getActionMasked();
        if (a == MotionEvent.ACTION_CANCEL) {
            release();
            return true;
        }
        if (e.isFromSource(InputDevice.SOURCE_MOUSE))
            return motion(e);
        if (mode == 2)
            return game(e);
        float x = e.getX(), y = e.getY();
        if (e.getPointerCount() > 1) {
            if (!multi) {
                release();
                multi = true;
            }
            x = (x + e.getX(1)) / 2;
            y = (y + e.getY(1)) / 2;
            float distance = (float)Math.hypot(e.getX() - e.getX(1), e.getY() - e.getY(1));
            if (a == MotionEvent.ACTION_MOVE && span > 0) {
                if (mode == 1 && zoom == 1 && Math.abs(distance - span) < 4) {
                    send("op", "scroll", "k", Math.round((y - lastY) * 4));
                } else {
                    zoom = Math.max(1, Math.min(5, zoom * distance / span));
                    panX += x - lastX;
                    panY += y - lastY;
                    layoutVideo();
                }
            }
            span = distance;
        } else if (a == MotionEvent.ACTION_DOWN) {
            multi = false;
            span = 0;
            drag = false;
            // A pinch starts with one finger. Defer clicks until the gesture
            // resolves, and never turn a letterbox tap into an edge click.
            if (mode == 0 && (Math.abs(x - getWidth() * .5f - panX) > ui.video.getWidth() * zoom * .5f ||
                              Math.abs(y - getHeight() * .5f - panY) > ui.video.getHeight() * zoom * .5f))
                multi = true;
        } else if (!multi && a == MotionEvent.ACTION_MOVE) {
            if (mode == 0) {
                if (!drag && Math.hypot(x - downX, y - downY) > ui.d(5)) {
                    drag = true;
                    absolute(downX, downY);
                    button(0, true);
                }
                if (drag)
                    absolute(x, y);
            } else {
                if (!drag && e.getEventTime() - e.getDownTime() > 380) {
                    drag = true;
                    button(0, true);
                }
                relative(x - lastX, y - lastY);
            }
        } else if (!multi && a == MotionEvent.ACTION_UP) {
            if (mode == 0 && !drag) {
                absolute(x, y);
                click(0);
            } else if (drag)
                button(0, false);
            else if (e.getEventTime() - e.getDownTime() < 220 && Math.hypot(x - downX, y - downY) < ui.d(8))
                click(0);
            else if (!drag && Math.hypot(x - downX, y - downY) < ui.d(8))
                click(1);
        }
        if (a == MotionEvent.ACTION_DOWN) {
            downX = x;
            downY = y;
        }
        lastX = x;
        lastY = y;
        return true;
    }
    float downX, downY;
    void direction(int k, boolean on) {
        if ((on ? directions.add(k) : directions.remove(k)) && !pressed.containsValue(k))
            key(k, on);
    }
    boolean game(MotionEvent e) {
        int a = e.getActionMasked(), index = e.getActionIndex(), id = e.getPointerId(index);
        float x = e.getX(index), y = e.getY(index);
        if (a == 0 || a == 5) {
            for (Map.Entry<String, PointF> entry : mappingPoints.entrySet()) {
                PointF p = entry.getValue();
                if (Math.hypot(x - p.x * getWidth(), y - p.y * getHeight()) < ui.d(32)) {
                    int k = entry.getKey().equals("SPACE") ? 32 : entry.getKey().charAt(0);
                    // A mapped button and the stick may share the same virtual key.
                    if (!pressed.containsValue(k) && !directions.contains(k))
                        key(k, true);
                    pressed.put(id, k);
                    return true;
                }
            }
            if (x < getWidth() * .36f && stick < 0)
                stick = id;
            else if (look < 0) {
                look = id;
                lastX = x;
                lastY = y;
            }
        }
        if (a == 1 || a == 6) {
            Integer k = pressed.remove(id);
            if (k != null && !pressed.containsValue(k) && !directions.contains(k))
                key(k, false);
            if (id == stick) {
                stick = -1;
                for (int v : new HashSet<>(directions))
                    direction(v, false);
            }
            if (id == look)
                look = -1;
        }
        for (int i = 0; i < e.getPointerCount(); i++) {
            if (e.getPointerId(i) == look) {
                relative(e.getX(i) - lastX, e.getY(i) - lastY);
                lastX = e.getX(i);
                lastY = e.getY(i);
            }
            if (e.getPointerId(i) == stick) {
                float dx = e.getX(i) - getWidth() * .18f, dy = e.getY(i) - getHeight() * .72f;
                direction(65, dx < -ui.d(12));
                direction(68, dx > ui.d(12));
                direction(87, dy < -ui.d(12));
                direction(83, dy > ui.d(12));
            }
        }
        return true;
    }
    void circle(Canvas c, float x, float y, float r, String title) {
        paint.setColor(0x668997AC);
        c.drawCircle(x, y, r, paint);
        paint.setColor(Color.WHITE);
        paint.setTextSize(ui.d(13));
        paint.setTextAlign(Paint.Align.CENTER);
        c.drawText(title, x, y + ui.d(4), paint);
    }
    float cursorX = -1, cursorY = -1;
    void cursor(float x, float y) {
        cursorX = x;
        cursorY = y;
        invalidate();
    }
    @Override
    protected void onDraw(Canvas c) {
        if (cursorX >= 0 && cursorY >= 0 && cursorX <= 1 && cursorY <= 1) {
            float x = (cursorX - .5f) * ui.video.getWidth() * zoom + panX + getWidth() * .5f;
            float y = (cursorY - .5f) * ui.video.getHeight() * zoom + panY + getHeight() * .5f;
            paint.setColor(Color.BLACK);
            c.drawCircle(x, y, ui.d(5), paint);
            paint.setColor(Color.WHITE);
            c.drawCircle(x, y, ui.d(3), paint);
        }
        if (mode != 2 || ui.isInPictureInPictureMode())
            return;
        circle(c, getWidth() * .18f, getHeight() * .72f, ui.d(62), "WASD");
        for (Map.Entry<String, PointF> e : mappingPoints.entrySet())
            circle(c, e.getValue().x * getWidth(), e.getValue().y * getHeight(), ui.d(30), e.getKey());
    }
    void pad() {
        send("op", "pad", "buttons", buttons, "lx", lx, "ly", ly, "rx", rx, "ry", ry, "lt", lt, "rt", rt);
    }
    boolean motion(MotionEvent e) {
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
        switch (e.getActionMasked()) {
        case MotionEvent.ACTION_SCROLL:
            send("op", "scroll", "k", (int)(120 * e.getAxisValue(9)));
            break;
        case MotionEvent.ACTION_BUTTON_PRESS:
        case MotionEvent.ACTION_BUTTON_RELEASE:
            button(e.getActionButton() == 1   ? 0
                   : e.getActionButton() == 2 ? 1
                                              : 2,
                   e.getActionMasked() == 11);
            break;
        default:
            absolute(e.getX(), e.getY());
        }
        return true;
    }
    boolean key(KeyEvent event) {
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
        key(k, down);
        return true;
    }
}
