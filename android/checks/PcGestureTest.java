package net.clearphone.mirror;

import android.app.*;
import android.content.Intent;
import android.os.Bundle;
import android.view.*;
import java.lang.reflect.Field;
import java.nio.charset.StandardCharsets;
import java.util.*;
import java.util.concurrent.BlockingQueue;
import org.json.JSONObject;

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
        int n = xy.length / 2;
        MotionEvent.PointerProperties[] ids = new MotionEvent.PointerProperties[n];
        MotionEvent.PointerCoords[] coords = new MotionEvent.PointerCoords[n];
        for (int i = 0; i < n; i++) {
            ids[i] = new MotionEvent.PointerProperties();
            ids[i].id = i;
            ids[i].toolType = MotionEvent.TOOL_TYPE_FINGER;
            coords[i] = new MotionEvent.PointerCoords();
            coords[i].x = xy[2 * i] * touch.getWidth();
            coords[i].y = xy[2 * i + 1] * touch.getHeight();
        }
        MotionEvent e = MotionEvent.obtain(1000, 1000 + elapsed, action, n, ids, coords, 0, 0, 1, 1, 0, 0,
                                           InputDevice.SOURCE_TOUCHSCREEN, flags);
        touch.onTouchEvent(e);
        e.recycle();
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
    private int takeDelta() throws Exception {
        byte[] b = queue.remove();
        JSONObject j = new JSONObject(new String(b, 5, b.length - 5, StandardCharsets.UTF_8));
        check(j.getBoolean("relative") && j.getInt("y") == 0, "relative movement");
        return j.getInt("x");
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
