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
        MotionEvent e = MotionEvent.obtain(1000, 1030, action, n, ids, coords, 0, 0, 1, 1, 0, 0,
                                           InputDevice.SOURCE_TOUCHSCREEN, 0);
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
        check(!ui.adaptive.isChecked() && !ui.control.isChecked(), "defaults");
        check(touch.getWidth() > 0 && touch.getHeight() > 0, "layout");
        ui.video.layout(0, 0, touch.getWidth(), touch.getHeight() / 2);
        event(0, .5f, .5f);
        event(1, .5f, .5f);
        expect();
        link.control = true;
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
        event(261, .4f, .5f, .6f, .5f);
        event(2, .3f, .5f, .8f, .5f);
        event(262, .3f, .5f, .8f, .5f);
        event(1, .3f, .5f);
        check(touch.zoom > 2 && touch.panX > 0, "zoom and pan");
        expect("release");
        touch.mode(1);
        event(0, .4f, .5f);
        event(261, .4f, .5f, .6f, .5f);
        event(2, .4f, .55f, .6f, .55f);
        event(3, .4f, .55f);
        expect("release", "release", "scroll", "release");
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
        expect("key87+", "key69+", "move", "move", "release");
        check(touch.pressed.isEmpty() && touch.directions.isEmpty() && touch.look == -1, "cancel");
        touch.combo(new int[] {17, 67});
        expect("key17+", "key67+", "key67-", "key17-");
        link.upload(new byte[32769]);
        check(queue.size() == 3 && queue.remove()[4] == 'J' && queue.remove().length == 32773 &&
                  queue.remove().length == 6,
              "chunk framing");
    }
}
