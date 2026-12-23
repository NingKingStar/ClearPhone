package org.clearphone.testinput;

import android.app.Activity;
import android.os.Bundle;
import android.util.Log;
import android.view.MotionEvent;
import android.view.View;

// Emulator-only input target for ClearPhoneTests::directEmulatorPolicy.
public class Probe extends Activity {
    @Override
    public void onCreate(Bundle state) {
        super.onCreate(state);
        View view = new View(this);
        view.setBackgroundColor(0xff335678);
        setContentView(view);
        view.setOnLongClickListener(v -> {
            Log.i("CPInput", "LONG");
            return true;
        });
        view.setOnClickListener(v -> Log.i("CPInput", "CLICK"));
    }

    private void record(MotionEvent event) {
        Log.i("CPInput", MotionEvent.actionToString(event.getAction()) + " "
                + Math.round(event.getRawX()) + " " + Math.round(event.getRawY()) + " "
                + event.getAxisValue(MotionEvent.AXIS_VSCROLL));
    }

    @Override
    public boolean dispatchTouchEvent(MotionEvent event) {
        record(event);
        return super.dispatchTouchEvent(event);
    }

    @Override
    public boolean dispatchGenericMotionEvent(MotionEvent event) {
        record(event);
        return true;
    }
}
