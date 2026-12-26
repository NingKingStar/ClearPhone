package net.clearphone.mirror;

import android.content.SharedPreferences;
import android.graphics.*;
import android.view.*;
import android.widget.FrameLayout;

// A child per control lets Android split fingers between the desktop, buttons and palm.
final class PcMouse extends FrameLayout {
    static final int LEFT = 0, RIGHT = 1, WHEEL = 2, PAD = 3, SWAP = 4, GRIP = 5, FOLD = 6, OPEN = 7;
    static final int KEYS = 8, SHORTCUTS = 9, INPUT = 10;
    private static final int[][] ZONES = {
        {0, 0, 59, 79}, {99, 0, 158, 79}, {59, 0, 99, 79}, {0, 79, 158, 151},
        {0, 203, 48, 249}, {48, 203, 112, 249}, {112, 203, 158, 249}, {0, 0, 46, 46},
        {0, 151, 51, 203}, {51, 151, 107, 203}, {107, 151, 158, 203}
    };
    private static final String[] LABELS = {
        "左键，按住滑动可拖拽", "右键，按住滑动可拖拽", "滚轮，上下滑动或轻点中键", "触控区，滑动移动指针，轻点左击",
        "换边，轻点移到另一侧", "移动虚拟鼠标，轻点打开设置", "收起虚拟鼠标", "展开虚拟鼠标，拖动可换边",
        "按键，打开虚拟键盘", "快捷键，打开组合键面板", "输入，打开手机输入法"
    };
    private final PcActivity ui;
    private final SharedPreferences prefs;
    private final Part[] parts = new Part[ZONES.length];
    private final PcMouseSkin skin = new PcMouseSkin();
    boolean expanded;
    boolean accelerate;
    private Part moving;
    int scalePercent, idlePercent;
    private float unit, xFraction, yFraction;
    private String orientation;
    private int left, top, right, bottom;
    private final Runnable fade = () -> {
        for (Part p : parts)
            if (p.active)
                return;
        animate().alpha(idlePercent / 100f).setDuration(240);
    };

    PcMouse(PcActivity a) {
        super(a);
        ui = a;
        prefs = a.getPreferences(0);
        scalePercent = prefs.getInt("mouseScale", 100);
        idlePercent = prefs.getInt("mouseIdle", 82);
        accelerate = prefs.getBoolean("mousePadBoost", true);
        setVisibility(GONE);
        setWillNotDraw(false);
        setClickable(true); // Consume gutters, including touches between rounded keys.
        setMotionEventSplittingEnabled(true);
        setElevation(ui.d(6));
        setOutlineProvider(new ViewOutlineProvider() {
            @Override
            public void getOutline(View v, Outline outline) {
                outline.setRoundRect(0, 0, getWidth(), getHeight(), unit * (expanded ? 38 : 23));
                outline.setAlpha(.38f);
            }
        });
        for (int i = 0; i < parts.length; ++i) {
            parts[i] = new Part(i);
            addView(parts[i]);
        }
    }

    View part(int id) {
        return parts[id];
    }
    void keyboardChanged(boolean open) {
        parts[INPUT].setContentDescription(open ? "输入，收起手机输入法" : LABELS[INPUT]);
        if (!open)
            ui.placeMenu();
        place();
        invalidate();
    }
    private boolean usable() {
        return ui.link != null && ui.link.control && ui.touch.mode != 2 && !ui.touch.gameTap && !ui.touch.editing &&
               !ui.isInPictureInPictureMode() && ui.menu.getVisibility() != VISIBLE && !ui.deckOpen();
    }
    void show(boolean open) {
        if (getVisibility() == VISIBLE && (open != expanded || !usable()))
            ui.touch.release();
        expanded = open;
        if (!usable()) {
            hide();
            return;
        }
        for (int i = 0; i < parts.length; i++)
            parts[i].setVisibility((i == OPEN) != expanded ? VISIBLE : GONE);
        setVisibility(VISIBLE);
        place();
        brighten();
        invalidate();
    }
    void hide() {
        if (getVisibility() == VISIBLE)
            clearTouches();
        setVisibility(GONE);
        removeCallbacks(fade);
    }
    void clearTouches() {
        if (moving != null) {
            moving = null;
            place();
        }
        for (Part p : parts)
            p.clear();
        invalidate();
        if (getVisibility() == VISIBLE)
            dimLater();
    }
    private void brighten() {
        animate().cancel();
        setAlpha(1f);
        dimLater();
    }
    private void dimLater() {
        removeCallbacks(fade);
        if (getVisibility() == VISIBLE)
            postDelayed(fade, 2200);
    }
    private static float limit(float v, float min, float max) {
        return Math.max(min, Math.min(max, v));
    }
    // Save normalized positions independently for landscape and portrait, never button state.
    void place() {
        int w = ui.stage.getWidth(), h = ui.stage.getHeight();
        if (getVisibility() != VISIBLE || w == 0 || h == 0)
            return;
        // A shortened portrait stage above the IME is still a portrait layout.
        boolean wide = ui.ime != null && ui.ime.active()
            ? getResources().getConfiguration().orientation == android.content.res.Configuration.ORIENTATION_LANDSCAPE
            : w > h;
        String next = wide ? "mouseWide" : "mouseTall";
        if (!next.equals(orientation)) {
            orientation = next;
            xFraction = prefs.getFloat(next + "X", 1);
            yFraction = prefs.getFloat(next + "Y", .84f);
        }
        int margin = ui.d(9);
        left = top = margin;
        int edge = w - margin, floor = h - margin;
        WindowInsets insets = getRootWindowInsets();
        if (insets != null && insets.getDisplayCutout() != null) {
            DisplayCutout cut = insets.getDisplayCutout();
            left = Math.max(left, cut.getSafeInsetLeft());
            top = Math.max(top, cut.getSafeInsetTop());
            edge = Math.min(edge, w - cut.getSafeInsetRight());
            floor = Math.min(floor, h - cut.getSafeInsetBottom());
        }
        if (ui.quickBar != null && ui.quickBar.getVisibility() == VISIBLE)
            floor -= ui.d(66);
        int dw = expanded ? PcMouseSkin.WIDTH : 46, dh = expanded ? PcMouseSkin.HEIGHT : 46;
        float preferred = getResources().getDisplayMetrics().density * (expanded ? scalePercent * .01f : 1f);
        unit = Math.max(.1f, Math.min(preferred, Math.min((edge - left) / (float)dw, (floor - top) / (float)dh)));
        int width = Math.round(dw * unit), height = Math.round(dh * unit);
        right = Math.max(left, edge - width);
        bottom = Math.max(top, floor - height);
        LayoutParams params = (LayoutParams)getLayoutParams();
        if (params.width != width || params.height != height) {
            params.width = width;
            params.height = height;
            setLayoutParams(params);
        }
        for (int i = 0; i < parts.length; ++i) {
            int[] zone = ZONES[i];
            int x = Math.round(zone[0] * unit), y = Math.round(zone[1] * unit);
            LayoutParams p = (LayoutParams)parts[i].getLayoutParams();
            int pw = Math.round(zone[2] * unit) - x, ph = Math.round(zone[3] * unit) - y;
            if (p.width != pw || p.height != ph || p.leftMargin != x || p.topMargin != y) {
                p.gravity = Gravity.TOP | Gravity.LEFT;
                p.width = pw;
                p.height = ph;
                p.leftMargin = x;
                p.topMargin = y;
                parts[i].setLayoutParams(p);
            }
        }
        position(left + (right - left) * xFraction, top + (bottom - top) * yFraction, true);
        invalidateOutline();
        invalidate();
    }
    // When the keyboard takes up the bottom of the screen a docked mouse may
    // no longer fit above or below the handle. Move the smaller control first,
    // without changing the user's saved menu position.
    private boolean shiftHandle(View handle, float y, int gap) {
        if (ui.ime == null || !ui.ime.active())
            return false;
        float above = y - gap - handle.getHeight();
        float below = y + getLayoutParams().height + gap;
        float last = ui.stage.getHeight() - ui.d(12) - handle.getHeight();
        if (above >= Math.max(top, ui.d(12)) && (below > last ||
                Math.abs(handle.getY() - above) <= Math.abs(handle.getY() - below)))
            handle.setY(above);
        else if (below <= last)
            handle.setY(below);
        else
            return false;
        return true;
    }
    private void position(float x, float y, boolean settle) {
        float px = limit(x, left, right), py = limit(y, top, bottom);
        if (settle) {
            if (px - left < ui.d(20))
                px = left;
            if (right - px < ui.d(20))
                px = right;
            // The menu handle must remain reachable even if it moves after the mouse.
            View h = ui.handle;
            if (h != null && h.getVisibility() == VISIBLE && h.getWidth() > 0) {
                int gap = ui.d(6);
                float before = h.getX() - getLayoutParams().width - gap;
                float after = h.getX() + h.getWidth() + gap;
                float above = h.getY() - getLayoutParams().height - gap;
                float below = h.getY() + h.getHeight() + gap;
                if (px > before && px < after && py > above && py < below && !shiftHandle(h, py, gap)) {
                    float beside = before >= left && (after > right || px - before < after - px) ? before : after;
                    float nearest = above >= top && (below > bottom || py - above < below - py) ? above : below;
                    if (nearest <= bottom && (px == left || px == right || beside > right ||
                                              Math.abs(py - nearest) < Math.abs(px - beside)))
                        py = nearest;
                    else
                        px = limit(beside, left, right);
                }
            }
        }
        setX(px);
        setY(py);
    }
    private void rememberPosition() {
        position(getX(), getY(), true);
        if (right > left)
            xFraction = (getX() - left) / (right - left);
        if (bottom > top)
            yFraction = (getY() - top) / (bottom - top);
        prefs.edit().putFloat(orientation + "X", xFraction).putFloat(orientation + "Y", yFraction).apply();
    }
    @Override
    protected void onDraw(Canvas c) {
        super.onDraw(c);
        int flags = moving == null ? 0 : 1 << GRIP;
        if (ui.ime != null && ui.ime.active())
            flags |= 1 << INPUT;
        for (Part p : parts)
            if (p.active && (moving == null || p.kind == OPEN))
                flags |= 1 << p.kind;
        skin.draw(c, unit, expanded, flags, ui.touch.mode, parts[WHEEL].wheelOffset);
    }

    private final class Part extends View {
        final int kind;
        int finger = -1;
        boolean active, moved, holding, suppressed;
        float startX, startY, previousX, previousY, wheelOffset;
        long startTime, sampleTime;
        private final Runnable holdWheel = () -> {
            if (active && !moved && usable()) {
                holding = true;
                ui.touch.mouseKey(WHEEL, -3, true);
                performHapticFeedback(HapticFeedbackConstants.LONG_PRESS);
            }
        };

        Part(int id) {
            super(ui);
            kind = id;
            setContentDescription(LABELS[id]);
            setClickable(true);
            setFocusable(true);
        }
        void clear() {
            removeCallbacks(holdWheel);
            active = moved = holding = suppressed = false;
            finger = -1;
            wheelOffset = 0;
        }
        private void press(boolean down) {
            ui.touch.mouseKey(kind, kind == RIGHT ? -2 : kind == WHEEL ? -3 : -1, down);
        }
        @Override
        public boolean performClick() {
            super.performClick();
            if (!usable() || getVisibility() != VISIBLE || PcMouse.this.getVisibility() != VISIBLE)
                return true;
            switch (kind) {
            case OPEN:
            case FOLD:
                show(kind == OPEN);
                break;
            case SWAP:
                position(PcMouse.this.getX() < (left + right) * .5f ? right : left,
                         PcMouse.this.getY(), true);
                rememberPosition();
                break;
            case GRIP:
                ui.touch.release();
                ui.inputSettings();
                break;
            case KEYS:
            case SHORTCUTS:
                ui.openKeys(kind == SHORTCUTS);
                break;
            case INPUT:
                ui.textInput();
                break;
            default:
                ui.touch.click(kind == RIGHT ? 1 : kind == WHEEL ? 2 : 0);
            }
            return true;
        }
        @Override
        public boolean onTouchEvent(MotionEvent e) {
            if (!usable())
                return true;
            int a = e.getActionMasked();
            if (a == MotionEvent.ACTION_DOWN && moving != null && kind != PAD)
                return true;
            if (a == MotionEvent.ACTION_DOWN)
                finger = e.getPointerId(0);
            int index = e.findPointerIndex(finger);
            if (a == MotionEvent.ACTION_POINTER_UP && e.getActionIndex() == index)
                a = MotionEvent.ACTION_UP;
            if (index < 0)
                a = MotionEvent.ACTION_CANCEL;
            float x = index < 0 ? previousX : e.getRawX(index);
            float y = index < 0 ? previousY : e.getRawY(index);
            if (a == MotionEvent.ACTION_DOWN) {
                brighten();
                active = true;
                startX = previousX = x;
                startY = previousY = y;
                startTime = sampleTime = e.getEventTime();
                if (kind == LEFT || kind == RIGHT) {
                    holding = true;
                    press(true);
                    if (parts[PAD].active)
                        parts[PAD].suppressed = true;
                } else if (kind == PAD)
                    suppressed = moving != null || ui.touch.mouseHeld();
                else if (kind == WHEEL)
                    postDelayed(holdWheel, 380);
                PcMouse.this.invalidate();
                return true;
            }
            if (!active)
                return true;
            boolean cancel = a == MotionEvent.ACTION_CANCEL ||
                             (a == MotionEvent.ACTION_UP && (e.getFlags() & MotionEvent.FLAG_CANCELED) != 0);
            if (!cancel && (a == MotionEvent.ACTION_MOVE || a == MotionEvent.ACTION_UP)) {
                float dx = x - startX, dy = y - startY;
                boolean local = kind != LEFT && kind != RIGHT && kind != WHEEL && kind != PAD;
                if (!moved && Math.hypot(dx, dy) >= ui.d(kind == PAD ? 2 : local ? 6 : 4))
                    moved = true;
                if (moved) {
                    if (local) {
                        // Both bottom rows double as handles. A swipe never invokes the tapped command.
                        if (moving == null && !suppressed && !parts[WHEEL].active) {
                            moving = this;
                            for (Part p : parts)
                                if (p != this && p.active)
                                    p.suppressed = true;
                            performHapticFeedback(HapticFeedbackConstants.CLOCK_TICK);
                        }
                        if (moving == this)
                            position(PcMouse.this.getX() + x - previousX, PcMouse.this.getY() + y - previousY, false);
                    } else if (kind == WHEEL && !holding) {
                        removeCallbacks(holdWheel);
                        float step = ui.d(12);
                        wheelOffset += (previousY - y) / step;
                        int ticks = (int)wheelOffset;
                        if (ticks != 0) {
                            ui.touch.send("op", "scroll", "k", 120 * Math.max(-10, Math.min(10, ticks)));
                            wheelOffset -= ticks;
                        }
                    } else if (kind == PAD || holding) {
                        float mx = x - previousX, my = y - previousY;
                        float gain = 1;
                        if (kind == PAD && accelerate && !ui.touch.mouseHeld()) {
                            // Distance in dp per ms. Fine movement and button drags stay linear.
                            float speed = (float)Math.hypot(mx, my) / getResources().getDisplayMetrics().density /
                                          Math.max(4L, e.getEventTime() - sampleTime);
                            float t = limit((speed - .28f) / .72f, 0, 1);
                            gain += 1.5f * t * t * (3 - 2 * t);
                        }
                        ui.touch.relative(mx * gain, my * gain);
                    }
                    sampleTime = e.getEventTime();
                    previousX = x;
                    previousY = y;
                    PcMouse.this.invalidate();
                }
            }
            if (cancel || a == MotionEvent.ACTION_UP) {
                boolean click = !cancel && !moved && !holding && !suppressed;
                if (holding)
                    press(false);
                if (moving == this) {
                    moving = null;
                    if (cancel)
                        place();
                    else
                        rememberPosition();
                }
                clear();
                if (click && kind == PAD && e.getEventTime() - startTime >= 380)
                    ui.touch.click(1);
                else if (click)
                    performClick();
                PcMouse.this.invalidate();
                dimLater();
            }
            return true;
        }
    }
}
