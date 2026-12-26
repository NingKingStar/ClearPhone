package net.clearphone.mirror;

import android.app.*;
import android.content.Intent;
import android.graphics.PointF;
import android.graphics.Rect;
import android.os.Bundle;
import android.view.*;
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
            runOnMainSync(() -> {
                try {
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
        View stage = ui.stage;
        int w = stage.getWidth(), h = stage.getHeight();
        stage.measure(View.MeasureSpec.makeMeasureSpec(w, View.MeasureSpec.EXACTLY),
                      View.MeasureSpec.makeMeasureSpec(h, View.MeasureSpec.EXACTLY));
        stage.layout(0, 0, w, h);
    }
    private PointF center(View view) {
        Rect bounds = new Rect(), stage = new Rect();
        check(view.isShown() && view.getGlobalVisibleRect(bounds) && ui.stage.getGlobalVisibleRect(stage),
              "missing mouse control " + view);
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
        check(actual.isEmpty(), "mouse control sent desktop input " + actual);
    }
    private int takeDelta() throws Exception {
        byte[] b = queue.remove();
        JSONObject j = new JSONObject(new String(b, 5, b.length - 5, StandardCharsets.UTF_8));
        check(j.getBoolean("relative") && j.getInt("y") == 0, "relative movement");
        return j.getInt("x");
    }
    // Dispatch through the real view hierarchy so Android splits each finger
    // between the floating mouse, shortcut bar and desktop as it would on screen.
    private void exerciseMouse() throws Exception {
        touch.mode(0);
        touch.mouseSpeed = 100;
        ui.stage.setVisibility(View.VISIBLE);
        ui.menu.setVisibility(View.GONE);
        ui.quickBar.setVisibility(View.VISIBLE);
        ui.mouse.show(true);
        layoutStage();
        expectNoInput();
        PointF left = part(PcMouse.LEFT), right = part(PcMouse.RIGHT);
        PointF end = new PointF(left.x + ui.d(18), left.y);
        stageEvent(ACTION_DOWN, left);
        expect("button0+");
        stageEvent(ACTION_MOVE, end);
        check(takeDelta() > 0, "left drag moves right while held");
        stageEvent(ACTION_UP, end);
        expect("button0-");

        // A second finger resting on the same key must not take over its drag.
        stageEvent(ACTION_DOWN, left);
        stageEvent(SECOND_DOWN, left, end);
        stageEvent(ACTION_POINTER_UP, left, end);
        expect("button0+", "button0-");
        MotionEvent last = fingersWithIds(ACTION_UP, elapsed + 24, 0, 1, end.x, end.y);
        try {
            ui.stage.dispatchTouchEvent(last);
        } finally {
            last.recycle();
        }
        expectNoInput();

        PointF pad = part(PcMouse.PAD), moved = new PointF(pad.x + ui.d(20), pad.y);
        stageEvent(ACTION_DOWN, left);
        stageEvent(SECOND_DOWN, left, pad);
        stageEvent(ACTION_MOVE, left, moved);
        stageEvent(SECOND_UP, left, moved);
        stageEvent(ACTION_UP, left);
        expect("button0+", "move", "button0-");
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

        PointF mode = part(PcMouse.MODE);
        stageEvent(ACTION_DOWN, left);
        expect("button0+");
        stageEvent(SECOND_DOWN, left, mode);
        stageEvent(SECOND_UP, left, mode);
        check(touch.mode == 1, "switch to relative mode");
        expectReleased("button0-");
        stageEvent(ACTION_MOVE, end);
        stageEvent(ACTION_UP, end);
        expectNoInput();
        tapPart(PcMouse.MODE);
        check(touch.mode == 0, "switch to direct mode");

        PointF grip = part(PcMouse.GRIP);
        int w = ui.stage.getWidth(), h = ui.stage.getHeight();
        PointF target = new PointF(w * (grip.x < w / 2f ? .85f : .15f), h * (grip.y < h / 2f ? .8f : .2f));
        stageEvent(ACTION_DOWN, grip);
        stageEvent(ACTION_MOVE, target);
        stageEvent(ACTION_UP, target);
        PointF after = part(PcMouse.GRIP);
        check(Math.hypot(after.x - grip.x, after.y - grip.y) > ui.d(4), "grip moves panel");
        tapPart(PcMouse.FOLD);
        layoutStage();
        check(!ui.mouse.expanded, "fold floating mouse");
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
    @SuppressWarnings("unchecked")
    private void exercise() throws Exception {
        PcLink link = new PcLink(ui, null, "", new JSONObject());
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
        check(!ui.adaptive.isChecked() && !ui.control.isChecked(), "defaults");
        check(touch.getWidth() > 0 && touch.getHeight() > 0, "layout");
        ui.video.layout(0, 0, touch.getWidth(), touch.getHeight() / 2);
        event(0, .5f, .5f);
        event(1, .5f, .5f);
        expect();
        link.control = true;
        touch.quick(17, true);
        timed(0, 560, .5f, .5f);
        timed(1, 625, .5f, .5f);
        touch.quick(17, false);
        expect("key17+", "move", "button0+", "button0-", "key17-");
        event(0, .27f, .5f);
        touch.quick(-1, true);
        touch.quick(-1, false);
        event(1, .27f, .5f);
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
        exerciseMouse();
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
    }
}
