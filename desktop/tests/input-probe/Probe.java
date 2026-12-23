package org.clearphone.testinput;

import android.app.Activity;
import android.os.Bundle;
import android.util.Log;
import android.view.MotionEvent;
import android.view.View;
import android.view.KeyEvent;
import android.widget.EditText;
import android.widget.LinearLayout;
import android.text.TextWatcher;
import android.text.Editable;

// Emulator-only input target for ClearPhoneTests::directEmulatorPolicy.
public class Probe extends Activity {
    @Override
    public void onCreate(Bundle state) {
        super.onCreate(state);
        LinearLayout layout = new LinearLayout(this);
        layout.setOrientation(LinearLayout.VERTICAL);
        EditText editor = new EditText(this);
        editor.setSingleLine(false);
        editor.setHint("Keyboard input probe");
        editor.setShowSoftInputOnFocus(false);
        editor.addTextChangedListener(new TextWatcher() {
            @Override public void beforeTextChanged(CharSequence s, int start, int count, int after) {}
            @Override public void onTextChanged(CharSequence s, int start, int before, int count) {
                Log.i("CPInput", "TEXT [" + s.toString().replace("\n", "\\n") + "]");
            }
            @Override public void afterTextChanged(Editable s) {}
        });
        editor.setOnFocusChangeListener((v, focused) -> Log.i("CPInput", "EDITOR " + focused));
        layout.addView(editor, new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.MATCH_PARENT, 0, 1));
        View view = new View(this);
        view.setBackgroundColor(0xff335678);
        layout.addView(view, new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.MATCH_PARENT, 0, 4));
        setContentView(layout);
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

    @Override
    public boolean dispatchKeyEvent(KeyEvent event) {
        Log.i("CPInput", "KEY " + event.getKeyCode() + " " + event.getAction());
        return super.dispatchKeyEvent(event);
    }
}
