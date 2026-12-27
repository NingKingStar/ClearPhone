package net.clearphone.mirror;

import android.app.*;
import android.content.*;
import android.database.Cursor;
import android.net.Uri;
import android.os.*;
import android.view.View;
import android.widget.FrameLayout;
import java.io.*;
import java.lang.reflect.Field;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.util.Arrays;
import java.util.Locale;
import java.util.concurrent.CountDownLatch;
import java.util.concurrent.FutureTask;
import java.util.concurrent.TimeUnit;
import java.util.function.BooleanSupplier;
import org.json.JSONObject;

// Only in the isolated test APK. Android runs the actual activity transitions and
// delivers the result. The document lives in this package and no host is dialed.
public final class PcPickerTest extends Instrumentation {
    private static final String PKG = "net.clearphone.pcprobe2";
    private static final Uri DOCUMENT = Uri.parse("content://" + PKG + ".test/map");
    private static final Uri FAILED = Uri.withAppendedPath(DOCUMENT, "error");
    private static final Uri BLOCKED = Uri.withAppendedPath(DOCUMENT, "blocked");
    private static final String INITIAL = "W 20 30", IMPORTED = "Q 40 50";
    private static final byte[] CONTENT = {0, 50, -1, 67};
    private PcActivity ui;
    private File file;
    private Picker picker;
    private View host;
    private Runnable timer;
    private boolean stopped;
    private boolean missingPicker;
    private int sequence;
    private String notice;

    public static final class Picker extends Activity {}

    public static final class Documents extends ContentProvider {
        static final CountDownLatch writing = new CountDownLatch(1), release = new CountDownLatch(1);
        @Override public boolean onCreate() { return true; }
        @Override public ParcelFileDescriptor openFile(Uri uri, String mode) throws FileNotFoundException {
            if (FAILED.equals(uri))
                throw new FileNotFoundException("simulated write failure");
            if (BLOCKED.equals(uri)) {
                writing.countDown();
                try {
                    if (!release.await(8, TimeUnit.SECONDS))
                        throw new FileNotFoundException("write test timed out");
                } catch (InterruptedException e) {
                    Thread.currentThread().interrupt();
                    throw new FileNotFoundException("write interrupted");
                }
            }
            return ParcelFileDescriptor.open(new File(getContext().getCacheDir(), "map"),
                                             ParcelFileDescriptor.parseMode(mode));
        }
        @Override public String getType(Uri uri) { return "text/plain"; }
        @Override public Cursor query(Uri u, String[] p, String s, String[] args, String order) { return null; }
        @Override public Uri insert(Uri u, ContentValues v) { return null; }
        @Override public int delete(Uri u, String s, String[] args) { return 0; }
        @Override public int update(Uri u, ContentValues v, String s, String[] args) { return 0; }
    }

    @Override public void onCreate(Bundle args) {
        super.onCreate(args);
        start();
    }
    @Override public void callActivityOnResume(Activity a) {
        super.callActivityOnResume(a);
        if (a instanceof Picker)
            picker = (Picker)a;
    }
    @Override public void callActivityOnStop(Activity a) {
        super.callActivityOnStop(a);
        if (a == ui)
            stopped = true;
    }

    private static void check(boolean ok, String detail) {
        if (!ok)
            throw new AssertionError(detail);
    }
    private void onUi(Runnable action) throws Exception {
        // Return assertion failures to the instrumentation thread for reporting.
        FutureTask<Void> task = new FutureTask<>(action, null);
        runOnMainSync(task);
        task.get();
    }
    private void await(BooleanSupplier ready, String detail) throws Exception {
        long end = SystemClock.elapsedRealtime() + 5000;
        boolean[] done = {false};
        do {
            runOnMainSync(() -> done[0] = ready.getAsBoolean());
            if (done[0])
                return;
            Thread.sleep(25);
        } while (SystemClock.elapsedRealtime() < end);
        throw new AssertionError(detail);
    }
    private void foreground() throws Exception {
        await(() -> ui.resumed && !ui.choosing && ui.hasWindowFocus(), "waiting for PC control");
    }
    private void installTimer() {
        // Keep the actual view hierarchy. Intercept just the retry deadline.
        ui.root = new FrameLayout(ui) {
            @Override public boolean postDelayed(Runnable action, long delay) {
                check(timer == null && delay == 1000, "unexpected retry timer");
                timer = action;
                return true;
            }
        };
    }
    private void showPicker(int id, boolean success, boolean expireInside, PcLink session) throws Exception {
        byte[] before = id == 2 ? CONTENT : IMPORTED.getBytes("UTF-8");
        Files.write(file.toPath(), before);
        onUi(() -> {
            stopped = false;
            picker = null;
            timer = null;
            check(ui.touch.load(INITIAL), "initial map");
            if (session == null) {
                ui.nearby.removeAllViews();
                host = new View(ui);
                ui.nearby.addView(host);
                ui.link = new PcLink(ui, null, "", new JSONObject());
                ui.disconnected("test", PcRetry.Disconnect.TRUSTED);
                check(timer != null && ui.cancelRetry.isShown() && !ui.nearby.isShown(), "start retry");
            } else {
                ui.link = session;
                ui.stage.setVisibility(View.VISIBLE);
                ui.attempts = 1; // Connected, but not enough frames yet to reset the count.
                ui.connected(session);
            }
            if (id != 3)
                ui.choose(id, id == 5, "test");
        });
        if (id == 3)
            dispatchFile(session, null, CONTENT, CONTENT.length); // Old PC without receipts.
        await(() -> picker != null && stopped && !ui.resumed && ui.choosing, "open picker " + id);
        onUi(() -> {
            String action = id == 2 || id == 4 ? Intent.ACTION_OPEN_DOCUMENT : Intent.ACTION_CREATE_DOCUMENT;
            check(action.equals(picker.getIntent().getAction()), "wrong picker action");
            if (expireInside)
                timer.run();
            check(ui.link == session && (session != null || ui.stage.getVisibility() != View.VISIBLE),
                  "background connection");
            if (success)
                picker.setResult(Activity.RESULT_OK, new Intent().setData(DOCUMENT));
            picker.finish();
        });
        foreground();
        onUi(() -> {
            if (session == null) {
                int generation = ui.scans;
                timer.run(); // A stale deadline after return or a duplicate callback.
                check(ui.scans == generation && ui.attempts == 0 && !ui.stage.isShown() && ui.link == null &&
                      !ui.cancelRetry.isShown() && ui.nearby.isShown() && ui.nearby.getChildAt(0) == host,
                      "retry revived or host list missing");
            } else {
                check(ui.link == session && ui.stage.isShown() && ui.attempts == 1 && timer == null,
                      "file operation ended session");
            }
        });
        if (id == 4 && success)
            await(() -> IMPORTED.equals(ui.touch.mapping), "map import");
        else
            onUi(() -> check(INITIAL.equals(ui.touch.mapping), "unexpected mapping change"));
        if (success && id == 2) {
            byte[] msg;
            long limit = SystemClock.elapsedRealtime() + 3000;
            do {
                msg = session.nextPacket();
                if (msg != null && msg[4] == 'F')
                    break;
            } while (SystemClock.elapsedRealtime() < limit);
            check(msg != null && msg[4] == 'F' && Arrays.equals(CONTENT, Arrays.copyOfRange(msg, 5, msg.length)),
                  "file upload");
        } else {
            byte[] expected = !success || id == 4 ? before : id == 3 ? CONTENT : INITIAL.getBytes("UTF-8");
            for (int i = 0; i < 100 && !Arrays.equals(expected, Files.readAllBytes(file.toPath())); i++)
                Thread.sleep(25);
            check(Arrays.equals(expected, Files.readAllBytes(file.toPath())), "document content " + id);
        }
        if (id == 3)
            check(receipt(session, 150) == null, "legacy PC must not receive fileStatus");
    }

    private PcLink session() throws Exception {
        PcLink pc = new PcLink(ui, null, "", new JSONObject(), text -> notice = text);
        Field active = PcLink.class.getDeclaredField("active");
        active.setAccessible(true);
        active.set(pc, true);
        pc.control = true;
        return pc;
    }
    private void attach(PcLink pc) throws Exception {
        onUi(() -> {
            ui.stop("disconnect");
            ui.link = pc;
            ui.stage.setVisibility(View.VISIBLE);
            ui.connected(pc);
        });
    }

    // Replay the same header and 64 KiB blocks as the PC. Null data streams
    // zeros for the maximum-size test without making a second 16 MiB buffer.
    private void dispatchFile(PcLink pc, String id, byte[] data, int size) throws Exception {
        JSONObject header = PcLink.json("op", "file", "size", size, "name", "test.bin");
        if (id != null)
            header.put("id", id);
        pc.dispatch(("J" + header).getBytes(StandardCharsets.UTF_8));
        for (int pos = 0; pos < size; pos += 65536) {
            int length = Math.min(size - pos, 65536);
            byte[] frame = new byte[length + 1];
            frame[0] = 'F';
            if (data != null)
                System.arraycopy(data, pos, frame, 1, length);
            pc.dispatch(frame);
        }
    }
    private String offer(PcLink pc, byte[] data) throws Exception {
        String id = String.format(Locale.ROOT, "%032x", ++sequence);
        dispatchFile(pc, id, data, data.length);
        return id;
    }
    private JSONObject receipt(PcLink pc, long timeout) throws Exception {
        long end = SystemClock.elapsedRealtime() + timeout;
        do {
            byte[] msg = pc.nextPacket();
            if (msg == null || msg[4] != 'J')
                continue;
            JSONObject body = new JSONObject(new String(msg, 5, msg.length - 5, StandardCharsets.UTF_8));
            if ("fileStatus".equals(body.optString("op")))
                return body;
        } while (SystemClock.elapsedRealtime() < end);
        return null;
    }
    private void expect(PcLink pc, String id, String state) throws Exception {
        JSONObject body = receipt(pc, 3000);
        check(body != null && id.equals(body.optString("id")) && state.equals(body.optString("state")),
              "expected " + id + " " + state + ", got " + body);
    }
    private void awaitPicker() throws Exception {
        await(() -> picker != null && stopped && !ui.resumed && ui.choosing, "no file picker");
    }
    private String openFile(PcLink pc, byte[] data) throws Exception {
        onUi(() -> {
            stopped = false;
            picker = null;
        });
        String id = offer(pc, data);
        expect(pc, id, "received");
        awaitPicker();
        onUi(() -> check(Intent.ACTION_CREATE_DOCUMENT.equals(picker.getIntent().getAction()), "save picker"));
        return id;
    }
    private void finishPicker(int result, Uri uri) throws Exception {
        onUi(() -> {
            picker.setResult(result, new Intent().setData(uri));
            picker.finish();
        });
        foreground();
    }
    private void save(PcLink pc, byte[] data) throws Exception {
        String id = openFile(pc, data);
        finishPicker(Activity.RESULT_OK, DOCUMENT);
        expect(pc, id, "saved");
        check(Arrays.equals(data, Files.readAllBytes(file.toPath())), "wrong saved bytes");
    }
    private void missingSelector() throws Exception {
        for (int size : new int[]{1, PcLink.MAX}) {
            for (boolean reconnect : new boolean[]{false, true}) {
                PcLink pc = session();
                attach(pc);
                String id = String.format(Locale.ROOT, "%032x", ++sequence);
                onUi(() -> missingPicker = true);
                try {
                    dispatchFile(pc, id, null, size);
                    expect(pc, id, "failed");
                    onUi(() -> check(!ui.choosing && ui.resumed && ui.link == pc, "failed launch left picker busy"));
                } finally {
                    onUi(() -> missingPicker = false);
                }
                if (reconnect)
                    attach(session());
                save(ui.link, CONTENT);
            }
        }
    }
    private void fileReceipts() throws Exception {
        missingSelector();
        PcLink pc = session();
        attach(pc);
        byte[] first = new byte[65537], second = {9, 3, 1};
        first[0] = 1;
        first[65535] = 2;
        first[65536] = 3;
        String id = openFile(pc, first);
        Picker original = picker;
        expect(pc, offer(pc, second), "busy");
        onUi(() -> notice = null);
        dispatchFile(pc, null, second, second.length);
        onUi(() -> check(notice != null && !notice.isEmpty(), "busy legacy sender needs local notice"));
        check(receipt(pc, 150) == null, "busy legacy sender received a reply");
        onUi(() -> check(picker == original && ui.choosing, "second file replaced the first picker"));
        try {
            finishPicker(Activity.RESULT_OK, BLOCKED);
            check(Documents.writing.await(3, TimeUnit.SECONDS), "document was not opened");
            expect(pc, offer(pc, second), "busy");
        } finally {
            Documents.release.countDown();
        }
        expect(pc, id, "saved");
        check(Arrays.equals(first, Files.readAllBytes(file.toPath())), "overlapping offers replaced first data");
        save(pc, second);
        for (int action : new int[]{4, 5}) {
            onUi(() -> {
                picker = null;
                stopped = false;
                ui.choose(action, action == 5, "test");
            });
            awaitPicker();
            expect(pc, offer(pc, first), "busy");
            finishPicker(Activity.RESULT_CANCELED, null);
            save(pc, first);
        }
        for (String outcome : new String[]{"cancel", "noUri", "writeError"}) {
            id = openFile(pc, second);
            boolean cancel = outcome.equals("cancel");
            finishPicker(cancel ? Activity.RESULT_CANCELED : Activity.RESULT_OK,
                         outcome.equals("writeError") ? FAILED : null);
            expect(pc, id, cancel ? "cancelled" : "failed");
            save(pc, second);
        }
        // The first picker may still save locally after a disconnect. Its
        // completion must never be acknowledged on the replacement connection.
        openFile(pc, first);
        PcLink next = session();
        attach(next);
        finishPicker(Activity.RESULT_OK, DOCUMENT);
        for (int i = 0; i < 100 && !Arrays.equals(first, Files.readAllBytes(file.toPath())); i++)
            Thread.sleep(25);
        check(Arrays.equals(first, Files.readAllBytes(file.toPath())), "lost file on disconnect");
        check(receipt(next, 200) == null && receipt(pc, 150) == null, "stale file acknowledgement");
        save(next, second);
    }

    @Override public void onStart() {
        Bundle result = new Bundle();
        try {
            check(PKG.equals(getTargetContext().getPackageName()), "requires isolated package");
            file = new File(getTargetContext().getCacheDir(), "map");
            addMonitor(new ActivityMonitor() {
                @Override public ActivityResult onStartActivity(Intent intent) {
                    if (Intent.ACTION_OPEN_DOCUMENT.equals(intent.getAction()) ||
                        Intent.ACTION_CREATE_DOCUMENT.equals(intent.getAction())) {
                        if (missingPicker)
                            intent.setClassName(PKG, PKG + ".MissingPicker");
                        else
                            intent.setClass(getTargetContext(), Picker.class);
                    }
                    return null;
                }
            });
            ui = (PcActivity)startActivitySync(
                new Intent(getTargetContext(), PcActivity.class).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK));
            foreground();
            runOnMainSync(this::installTimer);
            for (int id : new int[]{4, 5})
                for (boolean success : new boolean[]{false, true})
                    for (boolean expired : new boolean[]{false, true})
                        showPicker(id, success, expired, null);

            PcLink session = session();
            for (int id : new int[]{2, 3, 4, 5})
                for (boolean success : new boolean[]{false, true})
                    showPicker(id, success, false, session);
            fileReceipts();
            result.putString("result", "PASS");
        } catch (Throwable e) {
            result.putString("failure", android.util.Log.getStackTraceString(e));
        } finally {
            runOnMainSync(() -> {
                if (picker != null)
                    picker.finish();
                if (ui != null) {
                    ui.stop("");
                    ui.finish();
                }
            });
        }
        finish(result.containsKey("failure") ? Activity.RESULT_CANCELED : Activity.RESULT_OK, result);
    }
}
