package net.clearphone.mirror;

import android.content.ContentProvider;
import android.content.ContentValues;
import android.database.Cursor;
import android.net.Uri;
import android.os.Binder;
import android.os.Bundle;
import android.os.SystemClock;

/** Only an already authorized adb shell can exchange state. No credentials,
 * network commands, media or input go through this provider. */
public final class DirectBridge extends ContentProvider {
    private static String session = "", state = "", request = "";
    private static long seen, deadline;
    private static boolean foreground, lanBusy;

    static synchronized void visibility(boolean visible, boolean busy) {
        foreground = visible;
        lanBusy = busy;
        if (!visible && ("ask".equals(state) || "ready".equals(state))) state = "stop";
        if (!visible && "request".equals(state)) state = "idle";
    }

    static synchronized String current() {
        long now = SystemClock.elapsedRealtime();
        if (now > deadline) {
            if ("ask".equals(state) || "ready".equals(state)) state = "stop";
            if ("request".equals(state)) state = "idle";
        }
        // Hide a stale indicator, but keep the stop for a returning peer.
        if (now - seen > 6000) return "";
        return state;
    }

    static synchronized void choose(String expected, boolean yes) {
        if (!foreground || !expected.equals(current())) return;
        switch (state) {
            case "ask": state = yes ? "ready" : "stop"; break;
            case "idle":
                if (lanBusy || MirrorService.active) return;
                request = LanDiscovery.newRequestId();
                deadline = SystemClock.elapsedRealtime() + 30000;
                state = "request";
                break;
            case "request": state = "idle"; break;
            case "ready":
            case "live": state = "stop"; break;
        }
    }

    private static synchronized String exchange(String action, String id, boolean ask) {
        if (id == null || !id.matches("[0-9a-f]{32}")) return "stop";
        long now = SystemClock.elapsedRealtime();
        current();
        if ("begin".equals(action)) {
            if ((ask && !foreground) || MirrorService.active || lanBusy || (now - seen < 6000
                    && ("live".equals(state) || "ask".equals(state) || "ready".equals(state))))
                return "busy";
            session = id;
            deadline = now + 30000;
            state = ask ? "ask" : "live";
        } else if (!session.equals(id)) {
            return "gone";
        } else if ("idle".equals(action)) {
            if (!"request".equals(state)) state = "idle";
        } else if ("commit".equals(action)) {
            if ("ready".equals(state) && !lanBusy && !MirrorService.active) state = "live";
        } else if ("request".equals(state) && action.equals("allow" + request)) {
            state = foreground && !lanBusy && !MirrorService.active ? "live" : "idle";
        } else if ("request".equals(state) && action.equals("deny" + request)) {
            state = "idle";
        }
        seen = now;
        return "request".equals(state) ? "request" + request : state;
    }

    @Override public Bundle call(String method, String arg, Bundle extras) {
        if (Binder.getCallingUid() != 2000) throw new SecurityException("adb shell only");
        Bundle reply = new Bundle();
        reply.putString("cp", exchange(method, arg, LanDiscovery.askBeforeConnect(getContext())));
        return reply;
    }
    @Override public boolean onCreate() { return true; }
    @Override public Cursor query(Uri uri, String[] fields, String where, String[] args, String sort) { return null; }
    @Override public Uri insert(Uri uri, ContentValues values) { return null; }
    @Override public int delete(Uri uri, String where, String[] args) { return 0; }
    @Override public int update(Uri uri, ContentValues values, String where, String[] args) { return 0; }
    @Override public String getType(Uri uri) { return null; }
}
