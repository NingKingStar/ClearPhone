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
import java.nio.file.Files;
import java.util.Arrays;
import java.util.concurrent.FutureTask;
import java.util.function.BooleanSupplier;
import org.json.JSONObject;

// Only in the isolated test APK. Android runs the actual activity transitions and
// delivers the result. The document lives in this package and no host is dialed.
public final class PcPickerTest extends Instrumentation {
    private static final String PKG = "net.clearphone.pcprobe2";
    private static final Uri DOCUMENT = Uri.parse("content://" + PKG + ".test/map");
    private static final String INITIAL = "W 20 30", IMPORTED = "Q 40 50";
    private static final byte[] CONTENT = {0, 50, -1, 67};
    private PcActivity ui;
    private File file;
    private Picker picker;
    private View host;
    private Runnable timer;
    private boolean stopped;

    public static final class Picker extends Activity {}

    public static final class Documents extends ContentProvider {
        @Override public boolean onCreate() { return true; }
        @Override public ParcelFileDescriptor openFile(Uri uri, String mode) throws FileNotFoundException {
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
            if (id == 3)
                ui.receiveFile("test", CONTENT);
            else
                ui.choose(id, id == 5, "test");
        });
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
    }

    @Override public void onStart() {
        Bundle result = new Bundle();
        try {
            check(PKG.equals(getTargetContext().getPackageName()), "requires isolated package");
            file = new File(getTargetContext().getCacheDir(), "map");
            addMonitor(new ActivityMonitor() {
                @Override public ActivityResult onStartActivity(Intent intent) {
                    if (Intent.ACTION_OPEN_DOCUMENT.equals(intent.getAction()) ||
                        Intent.ACTION_CREATE_DOCUMENT.equals(intent.getAction()))
                        intent.setClass(getTargetContext(), Picker.class);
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

            PcLink session = new PcLink(ui, null, "", new JSONObject());
            Field active = PcLink.class.getDeclaredField("active");
            active.setAccessible(true);
            active.set(session, true);
            session.control = true;
            for (int id : new int[]{2, 3, 4, 5})
                for (boolean success : new boolean[]{false, true})
                    showPicker(id, success, false, session);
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
