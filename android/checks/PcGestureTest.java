package net.clearphone.mirror;

import android.app.*;
import android.content.Intent;
import android.graphics.PointF;
import android.graphics.Rect;
import android.os.Bundle;
import android.view.*;
import android.view.inputmethod.EditorInfo;
import android.view.inputmethod.InputConnection;
import android.widget.FrameLayout;
import android.widget.TextView;
import java.lang.reflect.Field;
import java.nio.charset.StandardCharsets;
import java.util.*;
import java.util.concurrent.BlockingQueue;
import org.json.JSONObject;
import static android.view.MotionEvent.*;

// Compiled only into an isolated test package. No host connection or OS input injection.
public final class PcGestureTest extends Instrumentation {
    private PcActivity ui;
    private PcTouch touch;
    private BlockingQueue<byte[]> queue;

    @Override
    public void onCreate(Bundle args) {
        super.onCreate(args);
        start();
    }
    @Override
    public void onStart() {
        Bundle out = new Bundle();
        try {
            if (!"net.clearphone.pcprobe2".equals(getTargetContext().getPackageName()))
                throw new AssertionError("requires isolated package");
            ui = (PcActivity)startActivitySync(
                new Intent(getTargetContext(), PcActivity.class).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK));
            waitForIdleSync();
            // The first layout can finish before the emulator grants window focus.
            // Keep the UI thread free to receive it before exercising input guards.
            boolean[] ready = {false};
            for (int i = 0; i < 100; i++) {
                runOnMainSync(() -> ready[0] = ui.resumed && ui.hasWindowFocus());
                if (ready[0])
                    break;
                Thread.sleep(50);
            }
            runOnMainSync(() -> {
                try {
                    check(ready[0] && ui.hasWindowFocus(), "test activity did not receive focus");
                    exercise();
                    out.putString("result", "PASS");
                } catch (Throwable e) {
                    out.putString("failure", android.util.Log.getStackTraceString(e));
                } finally {
                    ui.stop("");
                    ui.finish();
                }
            });
        } catch (Throwable e) {
            out.putString("failure", android.util.Log.getStackTraceString(e));
        }
        finish(out.containsKey("failure") ? Activity.RESULT_CANCELED : Activity.RESULT_OK, out);
    }
    private void check(boolean ok, String what) {
        if (!ok)
            throw new AssertionError(what);
    }
    private void event(int action, float... xy) {
        timed(action, 30, xy);
    }
    private void timed(int action, long elapsed, float... xy) {
        dispatch(action, elapsed, 0, xy);
    }
    private void dispatch(int action, long elapsed, int flags, float... xy) {
        for (int i = 0; i < xy.length; i += 2) {
            xy[i] *= touch.getWidth();
            xy[i + 1] *= touch.getHeight();
        }
        MotionEvent e = fingers(action, elapsed, flags, xy);
        try {
            touch.onTouchEvent(e);
        } finally {
            e.recycle();
        }
    }
    private MotionEvent fingers(int action, long elapsed, int flags, float... xy) {
        return fingersWithIds(action, elapsed, flags, 0, xy);
    }
    private MotionEvent fingersWithIds(int action, long elapsed, int flags, int first, float... xy) {
        int n = xy.length / 2;
        MotionEvent.PointerProperties[] ids = new MotionEvent.PointerProperties[n];
        MotionEvent.PointerCoords[] coords = new MotionEvent.PointerCoords[n];
        for (int i = 0; i < n; i++) {
            ids[i] = new MotionEvent.PointerProperties();
            ids[i].id = first + i;
            ids[i].toolType = MotionEvent.TOOL_TYPE_FINGER;
            coords[i] = new MotionEvent.PointerCoords();
            coords[i].x = xy[2 * i];
            coords[i].y = xy[2 * i + 1];
        }
        return MotionEvent.obtain(1000, 1000 + elapsed, action, n, ids, coords, 0, 0, 1, 1, 0, 0,
                                  InputDevice.SOURCE_TOUCHSCREEN, flags);
    }
    private static final int SECOND_DOWN = ACTION_POINTER_DOWN | (1 << ACTION_POINTER_INDEX_SHIFT);
    private static final int SECOND_UP = ACTION_POINTER_UP | (1 << ACTION_POINTER_INDEX_SHIFT);
    private long elapsed;
    private void stageEvent(int action, PointF... points) {
        float[] xy = new float[points.length * 2];
        for (int i = 0; i < points.length; i++) {
            xy[i * 2] = points[i].x;
            xy[i * 2 + 1] = points[i].y;
        }
        elapsed = action == ACTION_DOWN ? 0 : elapsed + 24;
        MotionEvent e = fingers(action, elapsed, 0, xy);
        try {
            check(ui.stage.dispatchTouchEvent(e), "unhandled stage event " + action);
        } finally {
            e.recycle();
        }
    }
    private void layoutStage() {
        layoutStage(ui.stage.getWidth(), ui.stage.getHeight());
    }
    private void layoutStage(int w, int h) {
        View stage = ui.stage;
        stage.measure(View.MeasureSpec.makeMeasureSpec(w, View.MeasureSpec.EXACTLY),
                      View.MeasureSpec.makeMeasureSpec(h, View.MeasureSpec.EXACTLY));
        stage.layout(0, 0, w, h);
    }
    private PointF center(View view) {
        Rect bounds = new Rect(), stage = new Rect();
        check(view.isShown() && view.getGlobalVisibleRect(bounds) && ui.stage.getGlobalVisibleRect(stage),
              "missing visible control " + view);
        return new PointF(bounds.exactCenterX() - stage.left, bounds.exactCenterY() - stage.top);
    }
    private PointF part(int id) {
        return center(ui.mouse.part(id));
    }
    private void tapPart(int id) {
        PointF p = part(id);
        stageEvent(ACTION_DOWN, p);
        stageEvent(ACTION_UP, p);
    }
    private List<String> ops() throws Exception {
        List<String> ops = new ArrayList<>();
        byte[] b;
        while ((b = queue.poll()) != null) {
            JSONObject j = new JSONObject(new String(b, 5, b.length - 5, StandardCharsets.UTF_8));
            String op = j.getString("op");
            if (j.has("down"))
                op += j.getInt("k") + (j.getBoolean("down") ? "+" : "-");
            ops.add(op);
        }
        return ops;
    }
    private void expect(String... want) throws Exception {
        List<String> actual = ops();
        check(actual.equals(Arrays.asList(want)), "expected " + Arrays.toString(want) + ", got " + actual);
    }
    private void expectReleased(String up) throws Exception {
        List<String> actual = ops();
        check(actual.contains("release") || actual.contains(up), "missing " + up + " in " + actual);
        actual.removeAll(Collections.singleton("release"));
        check(actual.isEmpty() || actual.equals(Collections.singletonList(up)), "unexpected input " + actual);
    }
    private void expectNoInput() throws Exception {
        List<String> actual = ops();
        actual.removeAll(Collections.singleton("release"));
        check(actual.isEmpty(), "overlay sent desktop input " + actual);
    }
    private int takeDelta() throws Exception {
        byte[] b = queue.remove();
        JSONObject j = new JSONObject(new String(b, 5, b.length - 5, StandardCharsets.UTF_8));
        check(j.getBoolean("relative") && j.getInt("y") == 0, "relative movement");
        return j.getInt("x");
    }
    private int padSwipe(int distance) throws Exception {
        PointF start = part(PcMouse.PAD), end = new PointF(start.x + ui.d(distance), start.y);
        PointF before = center(ui.mouse);
        stageEvent(ACTION_DOWN, start);
        stageEvent(ACTION_MOVE, end); // Each swipe takes the same 24 ms.
        stageEvent(ACTION_UP, end);
        int dx = takeDelta();
        check(center(ui.mouse).equals(before), "pointer movement must not move the panel");
        expect();
        return dx;
    }
    private void moveMousePanel(int id, boolean cancel) throws Exception {
        boolean expanded = ui.mouse.expanded;
        PointF start = part(id), before = center(ui.mouse);
        int w = ui.stage.getWidth();
        PointF end = new PointF(w * (before.x < w / 2f ? .95f : .05f), start.y);
        stageEvent(ACTION_DOWN, start);
        stageEvent(ACTION_MOVE, end);
        check(Math.abs(center(ui.mouse).x - before.x) > ui.d(4), "panel did not follow drag " + id);
        stageEvent(cancel ? ACTION_CANCEL : ACTION_UP, end);
        layoutStage();
        check(ui.mouse.expanded == expanded && !ui.deckOpen() && ui.mouse.isShown(),
              "panel drag fired a command " + id);
        PointF after = center(ui.mouse);
        if (cancel)
            check(Math.hypot(after.x - before.x, after.y - before.y) <= 1, "cancel restores mouse position");
        else
            check((after.x - before.x) * Math.signum(end.x - start.x) > ui.d(4), "panel drop " + id);
        expect();
    }
    private void independentMotion() throws Exception {
        PointF pad = part(PcMouse.PAD), grip = part(PcMouse.GRIP), start = center(ui.mouse);
        float inward = start.x < ui.stage.getWidth() / 2f ? 1 : -1;
        PointF shift = new PointF(grip.x + inward * ui.d(28), grip.y);
        PointF point = new PointF(pad.x - inward * ui.d(5), pad.y);
        stageEvent(ACTION_DOWN, pad);
        stageEvent(SECOND_DOWN, pad, grip);
        stageEvent(ACTION_MOVE, pad, shift);
        check((center(ui.mouse).x - start.x) * inward > ui.d(20), "second finger moves panel");
        expect();
        stageEvent(ACTION_MOVE, point, shift);
        check(takeDelta() == -inward * ui.d(5), "pointer follows only the pad finger");
        stageEvent(SECOND_UP, point, shift);
        stageEvent(ACTION_UP, point);
        expect();
    }
    private void moveMenu() throws Exception {
        PointF handle = center(ui.handle);
        PointF opposite = new PointF(ui.stage.getWidth() - handle.x, handle.y);
        stageEvent(ACTION_DOWN, handle);
        stageEvent(ACTION_MOVE, opposite);
        stageEvent(ACTION_UP, opposite);
        layoutStage();
        check(Math.abs(center(ui.handle).x - opposite.x) < ui.d(2), "menu handle changes edges");
        check(!ui.menu.isShown(), "dragging the handle activated menu");
        expectNoInput();
        openMenu();
        check((center(ui.menu).x - center(ui.handle).x) * (handle.x - opposite.x) > 0,
              "menu must open toward the desktop");
        ui.onBackPressed();
        layoutStage();
        expectNoInput();
    }
    // Dispatch through the real view hierarchy so Android splits each finger
    // between the floating mouse, shortcut bar and desktop as it would on screen.
    private void exerciseGameTap() throws Exception {
        ui.stage.setVisibility(View.VISIBLE);
        ui.connected(ui.link);
        ui.link.higherPrivilege = true;
        ui.showPrivilegeHint();
        check(ui.privilegeHint.isShown(), "higher privilege hint");
        ui.link.higherPrivilege = false;
        ui.showPrivilegeHint();
        check(!ui.privilegeHint.isShown(), "clear hint on return");
        ui.mode(2);
        layoutStage();
        layoutStage();
        check(ui.gameSwitch.isShown() && !ui.mouse.isShown(), "game switch available");
        checkPanelBounds(ui.gameSwitch);
        check(touch.load(PcTouch.DEFAULT_MAPPING), "default game buttons");
        expectNoInput();
        event(ACTION_DOWN, .52f, .47f);
        event(ACTION_UP, .52f, .47f);
        expect(); // A stationary camera finger must not fire.
        event(ACTION_DOWN, .91f, .71f);
        event(SECOND_DOWN, .91f, .71f, .12f, .19f);
        event(SECOND_UP, .91f, .71f, .12f, .19f);
        event(ACTION_UP, .91f, .71f);
        expect("button0+", "button1+", "button1-", "button0-");
        check(touch.load("Q 73 50\nLMB 85 71"), "custom game buttons");
        touch.floatingStick = true;
        event(ACTION_DOWN, .17f, .6f);
        event(ACTION_MOVE, .17f, .42f);
        event(SECOND_DOWN, .17f, .42f, .85f, .71f);
        event(517, .17f, .42f, .85f, .71f, .53f, .5f);
        event(ACTION_MOVE, .17f, .42f, .85f, .71f, .63f, .5f);
        expect("key87+", "button0+", "move");
        ui.gameSwitch.performClick();
        layoutStage();
        layoutStage();
        check(touch.mode == 0 && touch.gameTap && !ui.mouse.isShown() &&
              touch.pressed.isEmpty() && touch.directions.isEmpty() && touch.look == -1 &&
              touch.stick == -1 && !touch.mouseHeld(), "release all before menu taps");
        checkPanelBounds(ui.gameSwitch);
        event(ACTION_MOVE, .4f, .53f);
        event(ACTION_UP, .4f, .53f);
        expect("release");
        for (float x : new float[] {.17f, .73f, .5f}) {
            PointF tap = new PointF(touch.getWidth() * x, touch.getHeight() * .5f);
            stageEvent(ACTION_DOWN, tap);
            stageEvent(ACTION_UP, tap);
            byte[] b = queue.remove();
            JSONObject m = new JSONObject(new String(b, 5, b.length - 5, StandardCharsets.UTF_8));
            float u = .5f + (x - .5f) * touch.getWidth() / ui.video.getWidth();
            check(m.getString("op").equals("move") && !m.optBoolean("relative") && m.getInt("forButton") == 0 &&
                  Math.abs(m.getDouble("x") - u) < .001 && Math.abs(m.getDouble("y") - .5) < .001,
                  "menu tap targets absolute video position");
            expect("button0+", "button0-");
        }
        event(ACTION_DOWN, .5f, .5f);
        timed(ACTION_UP, 520, .5f, .5f);
        check(nextTarget() == 1, "long press targets a right click");
        expect("move", "button1+", "button1-");
        event(ACTION_DOWN, .5f, .5f);
        event(ACTION_MOVE, .6f, .5f);
        check(nextTarget() == 0, "drag targets a left press");
        expect("move", "button0+", "move");
        ui.onBackPressed();
        event(ACTION_UP, .6f, .5f);
        expect("release");
        check(touch.mode == 2 && !touch.gameTap && ui.gameSwitch.isShown(), "back to camera");
        event(ACTION_DOWN, .73f, .5f);
        event(ACTION_UP, .73f, .5f);
        expect("key81+", "key81-");
        ui.gameSwitch.performClick();
        layoutStage();
        expectNoInput();
        openMenu();
        check(!ui.gameSwitch.isShown(), "no game switch under menu");
        ui.onBackPressed();
        ui.openKeys(false);
        check(!ui.gameSwitch.isShown(), "no game switch over keys");
        ui.closeKeys();
        check(ui.gameSwitch.isShown() && !ui.mouse.isShown(), "return to game tap");
        ui.expandMouse();
        check(touch.mode == 1 && !touch.gameTap && !ui.gameSwitch.isShown(), "leave temporary tap");
        ui.mode(2);
        ui.editKeys();
        check(!ui.gameSwitch.isShown(), "do not cover layout editor");
        ui.finishLayout(false);
        ui.link.control = false;
        ui.updateGameSwitch();
        ui.gameSwitch.performClick();
        check(!ui.gameSwitch.isShown() && touch.mode == 2, "no game tap in view-only");
        ui.link.control = true;
        ui.mode(0);
        expectNoInput();
    }
    private int nextTarget() throws Exception {
        byte[] b = queue.element();
        return new JSONObject(new String(b, 5, b.length - 5, StandardCharsets.UTF_8)).getInt("forButton");
    }
    private void exerciseMouse() throws Exception {
        touch.mode(0);
        touch.mouseSpeed = 100;
        ui.stage.setVisibility(View.VISIBLE);
        ui.menu.setVisibility(View.GONE);
        ui.link.screens = new String[] {"Test display"};
        ui.connected(ui.link);
        ui.quickBar.setVisibility(View.VISIBLE);
        ui.mouse.show(true);
        layoutStage();
        expectNoInput();
        PointF left = part(PcMouse.LEFT), right = part(PcMouse.RIGHT);
        PointF end = new PointF(left.x + ui.d(36), left.y);
        stageEvent(ACTION_DOWN, left);
        expect("button0+");
        stageEvent(ACTION_MOVE, end);
        check(takeDelta() == ui.d(36), "left drag must not accelerate");
        stageEvent(ACTION_UP, end);
        expect("button0-");

        // A second finger resting on the same key must not take over its drag.
        stageEvent(ACTION_DOWN, left);
        PointF sameKey = new PointF(left.x + ui.d(8), left.y);
        stageEvent(SECOND_DOWN, left, sameKey);
        stageEvent(ACTION_POINTER_UP, left, sameKey);
        expect("button0+", "button0-");
        MotionEvent last = fingersWithIds(ACTION_UP, elapsed + 24, 0, 1, sameKey.x, sameKey.y);
        try {
            ui.stage.dispatchTouchEvent(last);
        } finally {
            last.recycle();
        }
        expectNoInput();

        check(ui.mouse.accelerate, "pad acceleration defaults on");
        check(padSwipe(5) == ui.d(5), "fine pointer motion must remain precise");
        check(padSwipe(36) >= 2 * ui.d(36), "fast pad motion accelerates");
        ui.mouse.accelerate = false;
        check(padSwipe(36) == ui.d(36), "disabled acceleration restores linear motion");
        ui.mouse.accelerate = true;
        PointF pad = part(PcMouse.PAD), moved = new PointF(pad.x + ui.d(20), pad.y);
        stageEvent(ACTION_DOWN, left);
        stageEvent(SECOND_DOWN, left, pad);
        expect("button0+");
        stageEvent(ACTION_MOVE, left, moved);
        check(takeDelta() == ui.d(20), "pad drag with a held button stays linear");
        stageEvent(SECOND_UP, left, moved);
        stageEvent(ACTION_UP, left);
        expect("button0-");
        tapPart(PcMouse.PAD);
        expect("button0+", "button0-");

        tapPart(PcMouse.WHEEL);
        expect("button2+", "button2-");
        PointF wheel = part(PcMouse.WHEEL), up = new PointF(wheel.x, wheel.y - ui.d(26));
        stageEvent(ACTION_DOWN, wheel);
        stageEvent(ACTION_MOVE, up);
        stageEvent(ACTION_UP, up);
        expect("scroll");
        stageEvent(ACTION_DOWN, wheel);
        stageEvent(ACTION_CANCEL, wheel);
        expectNoInput();

        PointF shortcut = center(ui.quickBar.getChildAt(0));
        for (boolean shortcutFirst : new boolean[] {true, false}) {
            PointF first = shortcutFirst ? shortcut : left, second = shortcutFirst ? left : shortcut;
            stageEvent(ACTION_DOWN, first);
            stageEvent(SECOND_DOWN, first, second);
            stageEvent(SECOND_UP, first, second);
            expect("button0+");
            stageEvent(ACTION_UP, first);
            expect("button0-");
        }

        stageEvent(ACTION_DOWN, right);
        expect("button1+");
        stageEvent(ACTION_CANCEL, right);
        expectReleased("button1-");
        tapPart(PcMouse.RIGHT);
        expect("button1+", "button1-");

        PointF handle = center(ui.handle);
        stageEvent(ACTION_DOWN, left);
        expect("button0+");
        stageEvent(SECOND_DOWN, left, handle);
        stageEvent(SECOND_UP, left, handle);
        layoutStage();
        expectReleased("button0-");
        clickLabel(ui.menu, "相对鼠标");
        check(touch.mode == 1 && ui.mouse.expanded, "switch to relative mode");
        stageEvent(ACTION_MOVE, end);
        stageEvent(ACTION_UP, end);
        expectNoInput();
        openMenu();
        clickLabel(ui.menu, "直接触控");
        check(touch.mode == 0, "switch to direct mode");
        if (!ui.mouse.expanded) {
            tapPart(PcMouse.OPEN);
            layoutStage();
        }
        expectNoInput();

        tapPart(PcMouse.SWAP);
        float side = center(ui.mouse).x - ui.stage.getWidth() / 2f;
        tapPart(PcMouse.SWAP);
        check(side * (center(ui.mouse).x - ui.stage.getWidth() / 2f) < 0 && touch.mode == 0,
              "swap edges without changing input mode");
        expect();
        moveMousePanel(PcMouse.SHORTCUTS, true);
        independentMotion();
        moveMenu();
        moveMenu();
        for (int id : new int[] {PcMouse.GRIP, PcMouse.SHORTCUTS, PcMouse.KEYS, PcMouse.INPUT,
                                 PcMouse.FOLD, PcMouse.SWAP})
            moveMousePanel(id, false);
        tapPart(PcMouse.FOLD);
        layoutStage();
        check(!ui.mouse.expanded, "fold floating mouse");
        expectNoInput();
        moveMousePanel(PcMouse.OPEN, false);
        tapPart(PcMouse.OPEN);
        layoutStage();
        check(ui.mouse.expanded && ui.mouse.part(PcMouse.LEFT).isShown(), "expand floating mouse");
        expectNoInput();

        ui.quickBar.setVisibility(View.GONE);
        ui.link.control = false;
        ui.mouse.show(true);
        check(ui.mouse.getVisibility() == View.GONE, "view-only hides floating mouse");
        ui.mouse.part(PcMouse.LEFT).performClick();
        expect();
        ui.link.control = true;
    }
    private View findLabel(View root, String label) {
        if (!root.isShown())
            return null;
        if (label.equals(root.getContentDescription()) ||
            (root instanceof TextView && label.contentEquals(((TextView)root).getText())))
            return root;
        if (root instanceof ViewGroup) {
            ViewGroup group = (ViewGroup)root;
            for (int i = 0; i < group.getChildCount(); ++i) {
                View match = findLabel(group.getChildAt(i), label);
                if (match != null)
                    return match;
            }
        }
        return null;
    }
    // The suite runs within one main-thread callback. Ordinary OnClickListeners
    // would otherwise be posted until after the test. Held keys use stageEvent.
    private void clickLabel(View root, String label) {
        View item = findLabel(root, label);
        check(item != null, "missing command " + label);
        while (item != root && !item.isClickable())
            item = (View)item.getParent();
        check(item != root && item.isEnabled() && item.performClick(), "inactive command " + label);
        layoutStage();
    }
    private PointF keyCenter(String label) {
        View key = findLabel(ui.deck, "电脑按键 " + label);
        check(key != null, "missing PC key " + label);
        return center(key);
    }
    private void tapKey(String label, int code) throws Exception {
        PointF point = keyCenter(label);
        stageEvent(ACTION_DOWN, point);
        expect("key" + code + "+");
        stageEvent(ACTION_UP, point);
        expect("key" + code + "-");
    }
    private void liftAfterDismissal(PointF point) throws Exception {
        // A removed key can lose its touch target. Lifting that finger must
        // never turn into a second key-up or a click on the desktop below it.
        MotionEvent up = fingers(ACTION_UP, elapsed + 24, 0, point.x, point.y);
        try {
            ui.stage.dispatchTouchEvent(up);
        } finally {
            up.recycle();
        }
        expectNoInput();
    }
    private void openMenu() throws Exception {
        PointF handle = center(ui.handle);
        stageEvent(ACTION_DOWN, handle);
        stageEvent(ACTION_UP, handle);
        layoutStage();
        check(ui.menu.isShown() && !ui.deckOpen(), "open control menu");
        expectNoInput();
    }
    private void checkPanelBounds(View view) {
        if (view instanceof TextView) {
            TextView text = (TextView)view;
            android.text.Layout layout = text.getLayout();
            int width = text.getWidth() - text.getCompoundPaddingLeft() - text.getCompoundPaddingRight();
            check(layout != null && layout.getLineCount() == 1 &&
                      layout.getLineEnd(0) == text.length() && layout.getEllipsisCount(0) == 0 &&
                      layout.getLineLeft(0) >= -1 && layout.getLineRight(0) <= width + 1,
                  "key label outside button " + text.getText());
        }
        if (!(view instanceof ViewGroup))
            return;
        ViewGroup parent = (ViewGroup)view;
        for (int i = 0; i < parent.getChildCount(); ++i) {
            View child = parent.getChildAt(i);
            check(child.getLeft() >= 0 && child.getRight() <= view.getWidth() && child.getWidth() > 0 &&
                      child.getTop() >= 0 && child.getBottom() <= view.getHeight() && child.getHeight() > 0,
                  "keyboard overflow " + child.getContentDescription());
            checkPanelBounds(child);
        }
    }
    private void checkPanelSizes() {
        for (String page : new String[] {"常用键", "字母", "F 键", "快捷键"}) {
            clickLabel(ui.deck, page);
            for (int w : new int[] {320, 760}) {
                int h = w == 320 ? 568 : 320;
                View panel = ui.deck;
                panel.measure(View.MeasureSpec.makeMeasureSpec(ui.d(w - 16), View.MeasureSpec.EXACTLY),
                              View.MeasureSpec.makeMeasureSpec(ui.d(h - 20), View.MeasureSpec.AT_MOST));
                panel.layout(0, 0, panel.getMeasuredWidth(), panel.getMeasuredHeight());
                check(panel.getWidth() <= ui.d(w - 16) && panel.getHeight() <= ui.d(h - 20), "panel bounds");
                checkPanelBounds(panel);
            }
        }
        ui.deck.requestLayout();
        layoutStage();
    }
    private boolean scrollAt(PointF p) {
        MotionEvent scroll = fingers(ACTION_SCROLL, 0, 0, p.x, p.y);
        scroll.setSource(InputDevice.SOURCE_MOUSE);
        try {
            return touch.motion(scroll);
        } finally {
            scroll.recycle();
        }
    }
    private void exerciseKeyMenus() throws Exception {
        ui.connected(ui.link);
        ui.quickBar.setVisibility(View.VISIBLE);
        ui.mouse.show(true);
        layoutStage();
        PointF edge = center(ui.quickBar);
        edge.x = ui.quickBar.getX() + ui.d(1);
        stageEvent(ACTION_DOWN, edge);
        stageEvent(ACTION_UP, edge);
        expectNoInput();
        tapPart(PcMouse.KEYS);
        layoutStage();
        check(ui.deckOpen() && !ui.mouse.isShown() && !ui.quickBar.isShown(), "mouse opens keyboard");
        expectNoInput();

        PointF ctrl = keyCenter("Ctrl"), tab = keyCenter("Tab");
        check(!scrollAt(ctrl), "mouse wheel over local keys leaked to host");
        expectNoInput();
        stageEvent(ACTION_DOWN, ctrl);
        touch.quick(17, false);
        stageEvent(SECOND_DOWN, ctrl, tab);
        expect("key17+", "key9+");
        stageEvent(SECOND_UP, ctrl, tab);
        expect("key9-");
        stageEvent(ACTION_UP, ctrl);
        expect("key17-");
        stageEvent(ACTION_DOWN, tab);
        expect("key9+");
        stageEvent(ACTION_CANCEL, tab);
        expectReleased("key9-");

        stageEvent(ACTION_DOWN, ctrl);
        expect("key17+");
        clickLabel(ui.deck, "字母");
        expectReleased("key17-");
        liftAfterDismissal(ctrl);
        tapKey("A", 65);
        clickLabel(ui.deck, "F 键");
        expectNoInput();
        tapKey("F1", 112);
        int oldTop = ui.deck.getTop();
        PointF f12 = keyCenter("F12");
        stageEvent(ACTION_DOWN, f12);
        expect("key123+");
        clickLabel(ui.deck, "上下移动按键面板");
        expectReleased("key123-");
        liftAfterDismissal(f12);
        if (ui.stage.getHeight() > ui.deck.getHeight() + ui.d(80))
            check(ui.deck.getTop() != oldTop, "move keyboard to opposite edge");
        clickLabel(ui.deck, "上下移动按键面板");
        clickLabel(ui.deck, "常用键");
        expectNoInput();
        tapKey("↑", 38);
        PointF esc = keyCenter("Esc");
        stageEvent(ACTION_DOWN, esc);
        expect("key27+");
        ui.onBackPressed();
        layoutStage();
        expectReleased("key27-");
        liftAfterDismissal(esc);
        check(!ui.deckOpen() && ui.mouse.isShown() && ui.mouse.expanded, "Back restores floating mouse");

        tapPart(PcMouse.SHORTCUTS);
        layoutStage();
        check(ui.deckOpen() && !ui.mouse.isShown(), "mouse opens shortcuts");
        expectNoInput();
        PointF paste = center(findLabel(ui.deck, "粘贴 Ctrl+V"));
        stageEvent(ACTION_DOWN, paste);
        clickLabel(ui.deck, "上下移动按键面板");
        liftAfterDismissal(paste);
        clickLabel(ui.deck, "上下移动按键面板");
        expectNoInput();
        PointF copy = center(findLabel(ui.deck, "复制 Ctrl+C"));
        stageEvent(ACTION_DOWN, copy);
        stageEvent(ACTION_UP, copy);
        expect("key17+", "key67+", "key67-", "key17-");
        clickLabel(ui.deck, "切换窗口 Alt+Tab");
        expect("key18+", "key9+", "key9-", "key18-");
        clickLabel(ui.deck, "恢复标签页 Ctrl+Shift+T");
        expect("key17+", "key16+", "key84+", "key84-", "key16-", "key17-");
        check(ui.deckOpen(), "keep shortcuts open for repeated use");
        checkPanelSizes();
        expectNoInput();
        View previous = findLabel(ui.deck, "复制 Ctrl+C");
        clickLabel(ui.deck, "收起按键面板");
        check(!ui.deckOpen(), "close keyboard by its own control");
        previous.performClick();
        expectNoInput();

        openMenu();
        check(!touch.key(new KeyEvent(KeyEvent.ACTION_DOWN, KeyEvent.KEYCODE_ENTER)) &&
                  !scrollAt(center(ui.menu)), "menu leaked external keyboard or wheel input");
        expectNoInput();
        checkPanelBounds(ui.bar);
        for (String group : new String[] {"操控", "游戏", "工具"}) {
            clickLabel(ui.menu, group);
            checkPanelBounds(ui.bar);
            ui.onBackPressed();
            layoutStage();
        }
        clickLabel(ui.menu, "画面");
        check(findLabel(ui.menu, "性能统计") != null, "display commands");
        ui.onBackPressed();
        layoutStage();
        check(ui.menu.isShown() && findLabel(ui.menu, "断开") != null, "Back returns to root menu");
        clickLabel(ui.menu, "电脑按键");
        check(ui.deckOpen() && !ui.menu.isShown(), "menu opens keyboard");
        expectNoInput();
        tapKey("Tab", 9);
        clickLabel(ui.deck, "快捷键");
        check(findLabel(ui.deck, "复制 Ctrl+C") != null, "keyboard to shortcuts");
        ui.onBackPressed();
        layoutStage();
        openMenu();
        clickLabel(ui.menu, "快捷键");
        check(ui.deckOpen() && findLabel(ui.deck, "复制 Ctrl+C") != null, "menu opens shortcuts");
        ui.onBackPressed();
        layoutStage();
        expectNoInput();

        ui.link.control = false;
        ui.connected(ui.link);
        ui.openKeys(false);
        ui.openKeys(true);
        check(!ui.deckOpen() && !ui.mouse.isShown(), "view-only blocks both keyboard entries");
        openMenu();
        for (String name : new String[] {"电脑按键", "快捷键", "游戏"})
            check(findLabel(ui.menu, name) == null, "view-only exposes " + name);
        ui.onBackPressed();
        expect();
        ui.link.control = true;
    }
    private void expectText(String... chunks) throws Exception {
        check(queue.size() == chunks.length, "unexpected text frame count");
        for (String text : chunks) {
            byte[] packet = queue.remove();
            check(packet[4] == 'J', "expected JSON text frame");
            JSONObject j = new JSONObject(new String(packet, 5, packet.length - 5, StandardCharsets.UTF_8));
            check("text".equals(j.getString("op")) && text.equals(j.getString("text")), "wrong text commit");
        }
    }
    private void editComposition(InputConnection input) throws Exception {
        input.setComposingText("a😀", 1);
        input.deleteSurroundingText(2, 0);
        check("a".contentEquals(input.getTextBeforeCursor(8, 0)), "delete two UTF-16 units");
        input.setComposingText("a😀", 1);
        input.deleteSurroundingTextInCodePoints(1, 0);
        check("a".contentEquals(input.getTextBeforeCursor(8, 0)), "delete one code point");
        input.setComposingText("abc", 1);
        input.setSelection(1, 1);
        input.deleteSurroundingText(0, 1);
        check("a".contentEquals(input.getTextBeforeCursor(8, 0)) &&
                  "c".contentEquals(input.getTextAfterCursor(8, 0)), "delete after composition caret");
        input.setComposingText("ni", 1);
        ui.dispatchKeyEvent(new KeyEvent(KeyEvent.ACTION_DOWN, KeyEvent.KEYCODE_DEL));
        ui.dispatchKeyEvent(new KeyEvent(KeyEvent.ACTION_UP, KeyEvent.KEYCODE_DEL));
        check("n".contentEquals(input.getTextBeforeCursor(8, 0)), "physical DEL edits composition");
        expect();
        input.beginBatchEdit();
        input.setComposingText("ni", 1);
        input.finishComposingText();
        expect();
        input.commitText("你", 1);
        input.endBatchEdit();
        expectText("你");
    }
    private void checkKeyboardDock() throws Exception {
        int w = ui.stage.getWidth(), h = ui.stage.getHeight();
        float offset = ui.menuOffset;
        boolean left = ui.menuLeft;
        ui.menuLeft = false;
        ui.menuOffset = 0;
        layoutStage(ui.d(360), ui.d(512));
        layoutStage();
        expectNoInput();
        if (center(ui.mouse).x > ui.stage.getWidth() / 2f)
            moveMousePanel(PcMouse.GRIP, false);
        moveMousePanel(PcMouse.INPUT, false);
        Rect mouse = new Rect(), handle = new Rect();
        check(ui.mouse.getGlobalVisibleRect(mouse) && ui.handle.getGlobalVisibleRect(handle) &&
              !Rect.intersects(mouse, handle) && mouse.right > ui.stage.getWidth() - ui.d(20),
              "docked keyboard mouse must stay at edge and clear handle");
        check(ui.ime.active() && ui.menuOffset == 0, "keyboard docking changed menu preference");
        ui.menuLeft = left;
        ui.menuOffset = offset;
        layoutStage(w, h);
        layoutStage();
        expectNoInput();
    }
    // Drive the app's InputConnection synchronously, before a system IME can
    // replace it or deliver unrelated edits to this isolated test session.
    private void exerciseIme() throws Exception {
        ui.connected(ui.link);
        ui.mouse.show(true);
        layoutStage();
        tapPart(PcMouse.INPUT);
        check(ui.ime.active(), "mouse starts direct text input");
        layoutStage();
        check(ui.mouse.isShown() && ui.mouse.expanded, "keyboard keeps mouse available");
        expectNoInput();
        checkKeyboardDock();
        moveMousePanel(PcMouse.INPUT, false);
        check(ui.ime.active() && padSwipe(8) > 0, "move mouse and pointer with keyboard open");
        moveMousePanel(PcMouse.GRIP, false);
        PointF left = part(PcMouse.LEFT), moved = new PointF(left.x + ui.d(12), left.y);
        stageEvent(ACTION_DOWN, left);
        stageEvent(ACTION_MOVE, moved);
        stageEvent(ACTION_UP, moved);
        expect("button0+", "move", "button0-");
        check(ui.ime.active() && !ui.touch.mouseHeld(), "mouse released independently of IME");
        InputConnection pending = ui.ime.onCreateInputConnection(new EditorInfo());
        check(pending != null && pending.setComposingText("ni", 1), "preedit before a click");
        tapPart(PcMouse.PAD);
        expect("button0+", "button0-");
        check(ui.ime.active() && !pending.commitText("你", 1), "click invalidates previous field");
        tapPart(PcMouse.INPUT);
        check(!ui.ime.active() && ui.mouse.isShown(), "input button hides only the keyboard");
        tapPart(PcMouse.INPUT);
        InputConnection input = ui.ime.onCreateInputConnection(new EditorInfo());
        check(input != null, "missing direct input connection");
        expectNoInput();
        editComposition(input);
        input.setComposingText("ni", 1);
        input.setComposingText("nihao", 1);
        expect();
        input.commitText("你好", 1);
        expectText("你好");
        input.commitText("，", 1);
        expectText("，");
        input.setComposingText("diannao", 1);
        expect();
        input.commitText("电脑", 1);
        expectText("电脑");
        input.finishComposingText();
        expect();
        input.setComposingText("测试", 1);
        expect();
        input.finishComposingText();
        expectText("测试");
        input.finishComposingText();
        expect();
        input.deleteSurroundingText(1, 0);
        expect("key8+", "key8-");
        input.sendKeyEvent(new KeyEvent(KeyEvent.ACTION_DOWN, KeyEvent.KEYCODE_ENTER));
        input.sendKeyEvent(new KeyEvent(KeyEvent.ACTION_UP, KeyEvent.KEYCODE_ENTER));
        expect("key13+", "key13-");
        String prefix = String.join("", Collections.nCopies(1023, "字"));
        input.commitText(prefix + "😀。", 1);
        expectText(prefix, "😀。");

        PcLink original = ui.link;
        input.beginBatchEdit();
        input.setComposingText("quxiao", 1);
        input.finishComposingText();
        ui.onBackPressed();
        check(!ui.ime.active() && ui.link == original && ui.mouse.isShown(), "Back restores mouse and session");
        input.endBatchEdit();
        input.finishComposingText();
        input.commitText("取消", 1);
        expectNoInput();
        ui.textInput();
        InputConnection next = ui.ime.onCreateInputConnection(new EditorInfo());
        check(next != null && ui.ime.active(), "reopen direct text input");
        input.commitText("旧连接", 1);
        expectNoInput();
        next.commitText("新连接", 1);
        expectText("新连接");
        ui.link.control = false;
        next.commitText("仅观看", 1);
        next.deleteSurroundingText(1, 0);
        ui.ime.close();
        ui.textInput();
        check(!ui.ime.active(), "view-only blocks direct text input");
        expectNoInput();
        ui.link.control = true;
        ui.textInput();
        InputConnection stale = ui.ime.onCreateInputConnection(new EditorInfo());
        check(stale != null && stale.setComposingText("jiu", 1), "prepare session switch");
        ui.link = new PcLink(ui, null, "", new JSONObject());
        ui.link.control = true;
        check(!stale.commitText("旧", 1) && !stale.deleteSurroundingText(1, 0), "reject late IME edits");
        ui.ime.close();
        ui.link = original;
        expectNoInput();
    }
    private void exerciseVideoRecovery() throws Exception {
        MirrorService.PendingVideoDial dial = new MirrorService.PendingVideoDial();
        try (java.net.Socket old = new java.net.Socket(); java.net.Socket resumed = new java.net.Socket()) {
            check(!dial.begin(null), "video requires a control connection");
            check(dial.begin(old) && !dial.begin(old), "single pending video handshake");
            check(!dial.finish(old, null), "lost control during video handshake");
            check(dial.begin(resumed), "resume after lost control");
            check(dial.finish(resumed, resumed), "resume dials video");
            check(dial.begin(old) && dial.begin(resumed), "new control can dial while previous dial is pending");
            check(!dial.finish(old, resumed), "late video may not replace resumed video");
            check(!dial.begin(resumed), "old completion may not clear new dial");
            check(dial.finish(resumed, resumed), "resumed connection owns the result");
            check(dial.begin(resumed) && dial.finish(resumed, resumed), "retry on same control");
        }
    }
    private void exerciseRetryList() throws Exception {
        View host = new View(ui);
        ui.nearby.removeAllViews();
        ui.nearby.addView(host);
        ui.disconnected("掉线", PcRetry.Disconnect.TRUSTED);
        check(ui.cancelRetry.isShown() && !ui.nearby.isShown() && ui.attempts == 1,
              "only offer cancel while waiting");
        PcLink resumed = new PcLink(ui, null, "", new JSONObject());
        resumed.control = true;
        ui.link = resumed;
        ui.connected(resumed);
        check(ui.cancelRetry.getVisibility() == View.GONE, "cancel hidden after reconnect");
        ui.size(1920, 1080, 60);
        check(ui.attempts == 1, "configuration alone is not recovery");
        ui.stop("已主动断开");
        check(!ui.cancelRetry.isShown() && ui.nearby.isShown() && ui.nearby.getChildAt(0) == host &&
              ui.attempts == 0, "manual disconnect restores the previous host");
        ui.link = new PcLink(ui, null, "", new JSONObject());
        ui.attempts = 3;
        ui.disconnected("超时", PcRetry.Disconnect.CONNECT_FAILED);
        check(!ui.cancelRetry.isShown() && ui.nearby.getChildCount() == 0 && ui.attempts == 0,
              "exhausted retries clear unavailable hosts");
        exerciseRetryBudget();
    }
    private void exerciseRetryBudget() {
        // Capture just the retry timer, without waiting seven seconds or contacting a host.
        FrameLayout root = ui.root;
        List<Long> delays = new ArrayList<>();
        List<Runnable> scheduled = new ArrayList<>();
        ui.root = new FrameLayout(ui) {
            @Override public boolean postDelayed(Runnable action, long delay) {
                delays.add(delay);
                scheduled.add(action);
                return true;
            }
        };
        try {
            for (boolean configured : new boolean[]{false, true}) {
                delays.clear();
                scheduled.clear();
                for (int i = 0; i < 4; i++) {
                    PcLink session = new PcLink(ui, null, "", new JSONObject());
                    ui.link = session;
                    if (configured) {
                        ui.connected(session);
                        ui.size(1920, 1080, 60);
                        ui.size(1280, 720, 60);
                        check(ui.attempts == i, "reconfiguration preserves backoff");
                    }
                    boolean granted = configured || i == 0;
                    ui.disconnected("断开", PcRetry.interrupted(granted, granted, granted,
                                                              new java.net.SocketTimeoutException()));
                }
                check(delays.equals(Arrays.asList(1000L, 2000L, 4000L)) &&
                      !ui.cancelRetry.isShown() && ui.attempts == 0, "bounded retry schedule");
            }
            for (boolean grantedOnce : new boolean[]{false, true}) {
                delays.clear();
                scheduled.clear();
                ui.link = new PcLink(ui, null, "", new JSONObject());
                ui.disconnected("掉线", PcRetry.Disconnect.TRUSTED);
                check(ui.attempts == 1, "pending trusted reconnect");
                PcLink retry = new PcLink(ui, null, "", new JSONObject());
                ui.link = retry;
                if (grantedOnce) {
                    ui.connected(retry);
                    ui.size(1920, 1080, 60);
                    check(ui.attempts == 1, "one-time grant failed before stable playback");
                }
                String reason = grantedOnce ? "单次授权断开" : "电脑拒绝";
                ui.disconnected(reason, PcRetry.interrupted(true, grantedOnce, false, new java.io.EOFException()));
                int generation = ui.scans;
                for (Runnable pending : scheduled)
                    pending.run();
                check(delays.equals(Arrays.asList(1000L)) && ui.scans == generation && ui.link == null &&
                      !ui.cancelRetry.isShown() && ui.attempts == 0 && reason.contentEquals(ui.status.getText()),
                      "refusal and one-time grants stop the old retry chain");
            }
            PcLink recovered = new PcLink(ui, null, "", new JSONObject());
            ui.link = recovered;
            ui.attempts = 2;
            ui.connected(recovered);
            ui.size(1920, 1080, 60);
            recovered.playback = new PcRetry();
            recovered.playback.releasedFrame();
            recovered.textureUpdated(0, 0);
            recovered.textureUpdated(0, 2_000_000_000L);
            check(ui.attempts == 2, "redrawing one frame does not restore retries");
            recovered.playback.releasedFrame();
            recovered.textureUpdated(0, 2_100_000_000L);
            check(ui.attempts == 2, "two frames are insufficient");
            recovered.playback.releasedFrame();
            recovered.textureUpdated(0, 2_200_000_000L);
            check(ui.attempts == 0, "stable video restores retries");
            ui.disconnected("再次断开", PcRetry.Disconnect.TRUSTED);
            check(ui.attempts == 1 && delays.get(delays.size() - 1) == 1000L, "fresh backoff");
            ui.cancelRetry.performClick();
            int generation = ui.scans;
            for (Runnable pending : scheduled)
                pending.run();
            check(ui.scans == generation && ui.link == null && !ui.cancelRetry.isShown() &&
                  ui.attempts == 0, "cancel invalidates delayed reconnect");
            exerciseRetryBoundaries(scheduled);
        } finally {
            ui.root = root;
        }
    }
    private void exerciseRetryBoundaries(List<Runnable> scheduled) {
        scheduled.clear();
        String id = "test-host";
        ui.getSharedPreferences("pc-hosts", 0).edit().putString(id, "test").apply();
        ui.getPreferences(0).edit().putBoolean("pcAdmin." + id, true).apply();
        ui.link = new PcLink(ui, null, "", new JSONObject());
        ui.link.host = id;
        ui.disconnected("掉线", PcRetry.Disconnect.TRUSTED);
        ui.forgetHost("other-host");
        check(ui.attempts == 1 && scheduled.size() == 1, "different host leaves timer intact");
        ui.link = new PcLink(ui, null, "", new JSONObject());
        ui.disconnected("超时", PcRetry.Disconnect.CONNECT_FAILED);
        check(ui.attempts == 2 && scheduled.size() == 2, "preserve host during transport failure");
        ui.forgetHost(id);
        for (Runnable pending : scheduled)
            pending.run();
        check(!ui.getSharedPreferences("pc-hosts", 0).contains(id) &&
              !ui.getPreferences(0).contains("pcAdmin." + id) &&
              ui.attempts == 0 && !ui.cancelRetry.isShown() && ui.nearby.isShown() &&
              ui.link == null && !ui.stage.isShown(), "forget invalidates all timers for that host");

        scheduled.clear();
        TextureView video = ui.video;
        List<Runnable> posted = new ArrayList<>();
        try {
            ui.choosing = true;
            ui.link = new PcLink(ui, null, "", new JSONObject());
            ui.disconnected("掉线", PcRetry.Disconnect.TRUSTED);
            check(scheduled.isEmpty() && ui.attempts == 0, "disconnect while opening picker");
            ui.choosing = false;
            ui.link = new PcLink(ui, null, "", new JSONObject());
            ui.disconnected("掉线", PcRetry.Disconnect.TRUSTED);
            ui.resumed = false;
            scheduled.get(0).run();
            ui.resumed = true;
            scheduled.get(0).run();
            check(ui.attempts == 0 && ui.nearby.isShown() && !ui.cancelRetry.isShown() &&
                  !ui.stage.isShown(), "timer expires during pause");

            // Pause after the timer fires, but before the posted surface check.
            ui.video = new TextureView(ui) {
                @Override public boolean post(Runnable action) { return posted.add(action); }
                @Override public boolean postDelayed(Runnable action, long delay) { return posted.add(action); }
            };
            ui.video.setLayoutParams(new FrameLayout.LayoutParams(-1, -1, Gravity.CENTER));
            ui.link = new PcLink(ui, null, "", new JSONObject());
            ui.disconnected("掉线", PcRetry.Disconnect.TRUSTED);
            scheduled.get(1).run();
            check(posted.size() == 1 && ui.stage.isShown(), "retry waiting for video surface");
            ui.resumed = false;
            posted.get(0).run();
            ui.resumed = true;
            posted.get(0).run();
            check(posted.size() == 1 && !ui.stage.isShown() && ui.nearby.isShown() &&
                  !ui.cancelRetry.isShown() && ui.link == null && ui.attempts == 0,
                  "pause invalidates queued surface check");
        } finally {
            ui.choosing = false;
            ui.resumed = true;
            ui.video = video;
        }
    }
    private void exerciseScreenRefusal(PcLink link, List<String> notices) throws Exception {
        link.remembered = true;
        for (boolean control : new boolean[]{false, true}) {
            link.control = control;
            for (String reason : new String[]{"privacy", "unavailable", "unknown"}) {
                JSONObject reply = PcLink.json("op", "screenBlocked", "reason", reason);
                link.dispatch(("J" + reply).getBytes(StandardCharsets.UTF_8));
                String expected = reason.equals("privacy") ? "隐私屏" : "目标屏幕不可用";
                check(notices.size() == 1 && notices.get(0).contains(expected), "screen refusal notice");
                notices.clear();
                check(ui.link == link && link.control == control && link.remembered, "keep granted session");
                check(queue.isEmpty(), "screen refusal must not retry");
                link.send("op", "ping");
                check(queue.size() == 1, "screen refusal must not disconnect");
                queue.remove();
            }
        }
        link.control = false;
        link.remembered = false;
    }
    private void checkResizedTap(float x, float y, double u, double v) throws Exception {
        event(ACTION_DOWN, x, y);
        event(ACTION_UP, x, y);
        byte[] b = queue.remove();
        JSONObject move = new JSONObject(new String(b, 5, b.length - 5, StandardCharsets.UTF_8));
        check(move.getString("op").equals("move") && !move.optBoolean("relative") &&
              move.getInt("forButton") == 0 && Math.abs(move.getDouble("x") - u) < .001 &&
              Math.abs(move.getDouble("y") - v) < .001, "absolute target after aspect change");
        expect("button0+", "button0-");
    }
    // Simulate decoder size changes and touches on the real Activity layout, without decoding any video.
    private void exerciseAspectChanges(PcLink link) throws Exception {
        int w = ui.stage.getWidth(), h = ui.stage.getHeight(), oldW = touch.width, oldH = touch.height;
        String mapping = touch.mapping;
        layoutStage(800, 800);
        ui.size(1920, 1080, 60);
        // Force the second measure pass normally scheduled by the stage layout listener.
        ui.stage.forceLayout();
        layoutStage();
        check(ui.video.getWidth() == 800 && ui.video.getHeight() == 450,
              "fit 16:9, got " + ui.video.getWidth() + "x" + ui.video.getHeight() +
                  ", touch " + touch.getWidth() + "x" + touch.getHeight());
        link.control = true;
        event(ACTION_DOWN, .4f, .5f);
        event(SECOND_DOWN, .4f, .5f, .6f, .5f);
        event(ACTION_MOVE, .3f, .55f, .8f, .55f);
        event(SECOND_UP, .3f, .55f, .8f, .55f);
        event(ACTION_UP, .3f, .55f);
        check(touch.zoom > 2 && touch.panX > 0 && touch.panY > 0, "zoom and pan before resize");
        event(ACTION_DOWN, .5f, .5f);
        event(ACTION_MOVE, .65f, .5f);
        expect("move", "button0+", "move");
        check(touch.mouseHeld(), "drag held before resize");
        ui.size(1080, 1920, 60);
        layoutStage();
        check(ui.video.getWidth() == 450 && ui.video.getHeight() == 800 && ui.video.getLeft() == 175,
              "fit portrait with side bars");
        check(!touch.mouseHeld() && touch.zoom == 1 && touch.panX == 0 && touch.panY == 0 &&
              ui.video.getScaleX() == 1 && ui.video.getScaleY() == 1 &&
              ui.video.getTranslationX() == 0 && ui.video.getTranslationY() == 0, "clear drag and transform");
        event(ACTION_MOVE, .7f, .5f);
        event(ACTION_UP, .7f, .5f);
        expect("release");
        for (float x : new float[] {.1f, .9f}) {
            event(ACTION_DOWN, x, .5f);
            event(ACTION_UP, x, .5f);
        }
        expect();
        checkResizedTap(287.5f / 800, .75f, .25, .75);

        check(touch.load("Q 75 50"), "temporary binding");
        touch.mode(2);
        event(ACTION_DOWN, .75f, .5f);
        expect("release", "key81+");
        ui.size(1600, 1200, 60);
        layoutStage();
        check(touch.pressed.isEmpty() && ui.video.getWidth() == 800 && ui.video.getHeight() == 600 &&
              ui.video.getTop() == 100, "clear held binding and fit 4:3");
        event(ACTION_UP, .75f, .5f);
        expect("release");
        touch.mode(0);
        expect("release");
        for (float y : new float[] {.05f, .95f}) {
            event(ACTION_DOWN, .5f, y);
            event(ACTION_UP, .5f, y);
        }
        expect();
        checkResizedTap(.75f, 250f / 800, .75, .25);
        link.control = false;
        check(touch.load(mapping), "restore bindings");
        ui.size(oldW, oldH, 60);
        layoutStage(w, h);
        layoutStage();
        expect();
    }
    @SuppressWarnings("unchecked")
    private void exercise() throws Exception {
        exerciseVideoRecovery();
        List<String> notices = new ArrayList<>();
        PcLink link = new PcLink(ui, null, "", new JSONObject(), notices::add);
        Field active = PcLink.class.getDeclaredField("active");
        active.setAccessible(true);
        active.set(link, true);
        Field outgoing = PcLink.class.getDeclaredField("outgoing");
        outgoing.setAccessible(true);
        queue = (BlockingQueue<byte[]>)outgoing.get(link);
        ui.link = link;
        touch = ui.touch;
        touch.mouseSpeed = touch.lookSpeed = 100;
        touch.floatingStick = false;
        check(!ui.adaptive.isChecked() && ui.control.isChecked() == ui.getPreferences(0).getBoolean("pcControl", true),
              "fixed bitrate and most recent mode");
        check(!link.control, "requesting control never grants control");
        exerciseScreenRefusal(link, notices);
        check(touch.getWidth() > 0 && touch.getHeight() > 0, "layout");
        exerciseAspectChanges(link);
        ui.video.layout(0, 0, touch.getWidth(), touch.getHeight() / 2);
        event(0, .5f, .5f);
        event(1, .5f, .5f);
        expect();
        link.control = true;
        int vw = ui.video.getWidth(), vh = ui.video.getHeight();
        ui.video.layout(0, 0, 0, 0);
        event(ACTION_DOWN, .5f, .5f);
        event(ACTION_UP, .5f, .5f);
        expect();
        ui.video.layout(0, 0, vw, vh);
        touch.quick(17, true);
        timed(0, 560, .5f, .5f);
        timed(1, 625, .5f, .5f);
        touch.quick(17, false);
        expect("key17+", "move", "button0+", "button0-", "key17-");
        event(0, .27f, .5f);
        touch.quick(-1, true);
        touch.quick(-1, false);
        event(1, .27f, .5f);
        check(nextTarget() == 0, "finger before auxiliary button");
        expect("move", "button0+", "button0-");
        event(0, .4f, .5f);
        dispatch(1, 65, MotionEvent.FLAG_CANCELED, .4f, .5f);
        expect("release");
        event(0, .5f, .05f);
        event(1, .5f, .05f);
        expect();
        event(0, .5f, .5f);
        event(1, .5f, .5f);
        expect("move", "button0+", "button0-");
        event(0, .5f, .5f);
        event(2, .64f, .5f);
        event(1, .64f, .5f);
        expect("move", "button0+", "move", "button0-");
        event(0, .4f, .5f);
        timed(1, 500, .4f, .5f);
        expect("move", "button1+", "button1-");
        event(0, .4f, .5f);
        event(2, .6f, .5f);
        touch.release();
        event(2, .8f, .5f);
        event(1, .8f, .5f);
        expect("move", "button0+", "move", "release");
        event(0, .4f, .5f);
        event(261, .4f, .5f, .6f, .5f);
        event(2, .3f, .5f, .8f, .5f);
        event(262, .3f, .5f, .8f, .5f);
        event(1, .3f, .5f);
        check(touch.zoom > 2 && touch.panX > 0, "zoom and pan");
        expect();
        touch.reset();
        event(0, .2f, .5f);
        event(261, .2f, .5f, .4f, .5f);
        event(2, .1f, .5f, .5f, .5f);
        check(Math.abs(touch.zoom - 2) < .01 && Math.abs(touch.panX / touch.getWidth() - .2f) < .01,
              "off-center pinch retains focus");
        event(262, .1f, .5f, .5f, .5f);
        event(1, .1f, .5f);
        expect();
        touch.mode(1);
        check(touch.zoom == 1 && touch.panX == 0 && touch.panY == 0, "relative mode restores scroll scale");
        event(0, .4f, .5f);
        event(261, .4f, .5f, .6f, .5f);
        event(2, .4f, .55f, .6f, .55f);
        event(2, .38f, .60f, .62f, .60f);
        event(3, .4f, .55f);
        expect("release", "scroll", "scroll", "release");
        check(touch.zoom == 1, "scroll does not turn into a pinch");
        event(0, .4f, .5f);
        event(261, .4f, .5f, .6f, .5f);
        event(2, .4f, .6f, .6f, .6f);
        event(262, .4f, .6f, .6f, .6f);
        event(261, .4f, .6f, .65f, .6f);
        event(262, .4f, .6f, .65f, .6f);
        event(1, .4f, .6f);
        expect("scroll");
        event(0, .4f, .5f);
        event(261, .4f, .5f, .6f, .5f);
        dispatch(262, 85, MotionEvent.FLAG_CANCELED, .4f, .5f, .6f, .5f);
        event(1, .4f, .5f);
        expect();
        event(0, .4f, .5f);
        timed(261, 510, .4f, .5f, .6f, .5f);
        timed(262, 565, .4f, .5f, .6f, .5f);
        timed(1, 600, .4f, .5f);
        expect();
        event(0, .4f, .5f);
        event(261, .4f, .5f, .6f, .5f);
        event(262, .4f, .5f, .6f, .5f);
        event(1, .4f, .5f);
        expect("button1+", "button1-");
        event(0, .4f, .5f);
        timed(2, 80, .5f, .5f);
        timed(2, 800, .6f, .5f);
        timed(1, 940, .7f, .5f);
        expect("move", "move", "move");
        event(0, .4f, .5f);
        timed(2, 520, .5f, .5f);
        timed(1, 640, .5f, .5f);
        expect("button0+", "move", "button0-");
        touch.quick(-1, true);
        event(0, .4f, .5f);
        timed(2, 510, .6f, .5f);
        timed(1, 640, .6f, .5f);
        event(0, .3f, .5f);
        event(1, .5f, .5f);
        touch.quick(-1, false);
        expect("button0+", "move", "move", "button0-");
        touch.quick(17, true);
        touch.combo(new int[] {17, 67});
        touch.quick(17, false);
        expect("key17+", "key67+", "key67-", "key17-");
        touch.quick(-1, true);
        MotionEvent cancelMouse = MotionEvent.obtain(1000, 1100, MotionEvent.ACTION_CANCEL, 0f, 0f, 0);
        cancelMouse.setSource(InputDevice.SOURCE_MOUSE);
        check(touch.motion(cancelMouse), "mouse cancellation consumed");
        cancelMouse.recycle();
        touch.quick(-1, false);
        expect("button0+", "release");
        touch.release();
        expect("release");
        touch.mouseSpeed = 25;
        for (int i = 0; i < 12; i++)
            touch.relative(1, 0);
        check(takeDelta() + takeDelta() + takeDelta() == 3, "fine motion retains fractions");
        expect();
        check(touch.load("W 83 74\nE 91 54"), "valid map");
        check(!touch.load("E 10 10\nE 11 11") && touch.mappingPoints.containsKey("W"), "bad map");
        touch.mode(2);
        event(0, .18f, .6f);
        event(261, .18f, .6f, .83f, .74f);
        event(262, .18f, .6f, .83f, .74f);
        expect("release", "key87+");
        event(1, .18f, .6f);
        expect("key87-");
        event(0, .83f, .74f);
        event(261, .83f, .74f, .18f, .6f);
        event(262, .83f, .74f, .18f, .6f);
        expect("key87+");
        event(1, .83f, .74f);
        expect("key87-");
        event(0, .18f, .6f);
        event(261, .18f, .6f, .91f, .54f);
        event(517, .18f, .6f, .91f, .54f, .55f, .31f);
        event(2, .18f, .6f, .91f, .54f, .68f, .32f);
        event(3, .18f, .6f);
        expect("key87+", "key69+", "move", "release");
        check(touch.pressed.isEmpty() && touch.directions.isEmpty() && touch.look == -1, "cancel");
        touch.combo(new int[] {17, 67});
        expect("key17+", "key67+", "key67-", "key17-");
        touch.key(new KeyEvent(KeyEvent.ACTION_DOWN, KeyEvent.KEYCODE_W));
        event(0, .18f, .6f);
        touch.key(new KeyEvent(KeyEvent.ACTION_UP, KeyEvent.KEYCODE_W));
        expect("key87+");
        event(1, .18f, .6f);
        expect("key87-");
        touch.key(new KeyEvent(0, KeyEvent.KEYCODE_SHIFT_LEFT));
        touch.key(new KeyEvent(0, KeyEvent.KEYCODE_SHIFT_RIGHT));
        touch.key(new KeyEvent(1, KeyEvent.KEYCODE_SHIFT_LEFT));
        expect("key16+");
        touch.key(new KeyEvent(1, KeyEvent.KEYCODE_SHIFT_RIGHT));
        expect("key16-");
        touch.floatingStick = true;
        event(0, .11f, .41f);
        expect();
        event(2, .25f, .3f);
        expect("key68+", "key87+");
        event(2, .11f, .41f);
        event(1, .11f, .41f);
        expect("key68-", "key87-");
        touch.lookSpeed = 150;
        touch.relative(8, 0);
        check(takeDelta() == 12, "independent look speed");
        check(touch.load("LMB 80 80\nSHIFT 70 55\nF12 55 30"), "extended map");
        check(!touch.load("F13 70 10"), "unsupported code");
        event(0, .8f, .8f);
        event(261, .8f, .8f, .7f, .55f);
        event(262, .8f, .8f, .7f, .55f);
        event(1, .8f, .8f);
        expect("button0+", "key16+", "key16-", "button0-");
        touch.beginEdit();
        event(0, .8f, .8f);
        event(2, .55f, .7f);
        event(1, .55f, .7f);
        check(Math.abs(touch.mappingPoints.get("LMB").x - .55f) < .01, "move binding");
        touch.endEdit(false);
        check(Math.abs(touch.mappingPoints.get("LMB").x - .8f) < .01, "discard layout");
        expect("release", "release");
        exerciseGameTap();
        exerciseMouse();
        exerciseKeyMenus();
        link.upload(new byte[32769]);
        check(queue.size() == 3 && link.nextPacket()[4] == 'J' && link.nextPacket().length == 32773 &&
                  link.nextPacket().length == 6, "chunk framing");
        // Slow writer: the third file chunk must wait behind the release.
        java.util.concurrent.FutureTask<Void> upload = new java.util.concurrent.FutureTask<>(() -> {
            link.upload(new byte[98304]);
            return null;
        });
        new Thread(upload).start();
        for (int n = 0; n < 100 && queue.size() < 3; n++)
            Thread.sleep(2);
        check(queue.size() == 3, "file chunk limit");
        touch.release();
        check(link.nextPacket()[4] == 'J' && link.nextPacket()[4] == 'F' && link.nextPacket()[4] == 'F' &&
                  link.nextPacket()[4] == 'J', "interactive queue space");
        upload.get(2, java.util.concurrent.TimeUnit.SECONDS);
        check(link.nextPacket()[4] == 'F' && queue.isEmpty(), "file resumes");
        exerciseIme();
        exerciseRetryList();
    }
}
