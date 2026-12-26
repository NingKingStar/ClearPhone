package net.clearphone.mirror;

import android.os.Build;
import android.text.*;
import android.view.*;
import android.view.inputmethod.*;

// A focus target for the phone IME. Only the current composition lives here.
// Committed text goes straight to the authorized computer, never to a local field.
final class PcIme extends View {
    private final PcActivity ui;
    private final InputMethodManager manager;
    private PcLink session;
    private Connection editor;
    private boolean shown, restoreBar;
    private final Runnable showKeyboard = this::show;
    private final Runnable checkKeyboard = () -> {
        if (!shown)
            close();
    };

    PcIme(PcActivity owner) {
        super(owner);
        ui = owner;
        manager = owner.getSystemService(InputMethodManager.class);
        setImportantForAutofill(IMPORTANT_FOR_AUTOFILL_NO_EXCLUDE_DESCENDANTS);
        setImportantForAccessibility(IMPORTANT_FOR_ACCESSIBILITY_NO);
        setVisibility(GONE);
        setFocusableInTouchMode(true);
        setSaveEnabled(false);
    }
    boolean active() {
        return session != null && session == ui.link && ui.canType() && !ui.menu.isShown() &&
               !ui.deckOpen() && isShown();
    }
    void open() {
        if (!ui.canType() || ui.deckOpen() || ui.menu.isShown())
            return;
        if (active()) {
            close();
            return;
        }
        ui.touch.release();
        session = ui.link;
        restoreBar = ui.quickBar.isShown();
        ui.quickBar.setVisibility(GONE);
        setVisibility(VISIBLE);
        ui.mouse.keyboardChanged(true);
        if (!requestFocus()) {
            close();
            return;
        }
        manager.restartInput(this);
        post(showKeyboard);
        requestApplyInsets();
    }
    private void show() {
        if (!active() || !hasFocus() || !hasWindowFocus() || !manager.showSoftInput(this, 0)) {
            close();
            return;
        }
        // A hardware keyboard or disabled IME can leave the request unanswered.
        postDelayed(checkKeyboard, 2500);
    }
    void close() {
        if (session == null)
            return;
        session = null;
        removeCallbacks(showKeyboard);
        removeCallbacks(checkKeyboard);
        shown = false;
        if (editor != null)
            editor.closeConnection();
        if (hasFocus()) {
            manager.hideSoftInputFromWindow(getWindowToken(), 0);
            clearFocus();
        }
        setVisibility(GONE);
        resize(0);
        ui.quickBar.setVisibility(restoreBar && ui.canType() ? VISIBLE : GONE);
        ui.mouse.keyboardChanged(false);
        ui.mouse.show(ui.mouse.expanded);
    }
    void pointerDown() {
        if (active() && editor != null && editor.getEditable().length() > 0) {
            // The click may focus a different field. Discard unfinished input
            // and reject late candidates from the previous editor.
            editor.closeConnection();
            manager.restartInput(this);
        }
    }
    // Android 15+ can lay the full-screen stream behind the keyboard. Account
    // for the space that the system has already taken from the root view.
    void insets(WindowInsets insets) {
        if (session == null)
            return;
        if (Build.VERSION.SDK_INT < 30) {
            int keyboard = insets.getSystemWindowInsetBottom() - insets.getStableInsetBottom();
            if (keyboard > ui.d(70)) {
                shown = true;
                resize(keyboard);
            } else if (shown)
                close();
        } else if (insets.isVisible(WindowInsets.Type.ime())) {
            shown = true;
            int height = ui.getWindowManager().getCurrentWindowMetrics().getBounds().height();
            int removed = Math.max(0, height - ui.root.getHeight());
            resize(Math.max(0, insets.getInsets(WindowInsets.Type.ime()).bottom - removed));
        } else if (shown)
            close();
    }
    private void resize(int bottom) {
        android.widget.FrameLayout.LayoutParams params =
            (android.widget.FrameLayout.LayoutParams)ui.stage.getLayoutParams();
        if (params.bottomMargin != bottom) {
            params.bottomMargin = bottom;
            ui.stage.setLayoutParams(params);
        }
    }
    @Override
    public boolean onKeyPreIme(int keyCode, KeyEvent event) {
        if (keyCode == KeyEvent.KEYCODE_BACK && active()) {
            if (event.getAction() == KeyEvent.ACTION_UP && !event.isCanceled())
                close();
            return true;
        }
        return super.onKeyPreIme(keyCode, event);
    }
    @Override
    public boolean onCheckIsTextEditor() {
        return active();
    }
    boolean editComposition(KeyEvent event) {
        if (editor == null || editor.getEditable().length() == 0)
            return false;
        switch (event.getKeyCode()) {
        case KeyEvent.KEYCODE_DEL:
        case KeyEvent.KEYCODE_FORWARD_DEL:
        case KeyEvent.KEYCODE_ENTER:
        case KeyEvent.KEYCODE_NUMPAD_ENTER:
            return editor.sendKeyEvent(event);
        default:
            return false;
        }
    }
    @Override
    public InputConnection onCreateInputConnection(EditorInfo info) {
        if (!active())
            return null;
        if (editor != null)
            editor.closeConnection();
        info.inputType = InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_FLAG_MULTI_LINE;
        info.imeOptions = EditorInfo.IME_ACTION_NONE | EditorInfo.IME_FLAG_NO_EXTRACT_UI |
                          EditorInfo.IME_FLAG_NO_FULLSCREEN | EditorInfo.IME_FLAG_NO_PERSONALIZED_LEARNING;
        info.initialSelStart = info.initialSelEnd = 0;
        return editor = new Connection();
    }

    private final class Connection extends BaseInputConnection {
        private int batchDepth;
        private boolean finishing;

        Connection() {
            super(PcIme.this, true);
        }
        private boolean valid() {
            return editor == this && active() && hasFocus() && hasWindowFocus();
        }
        @Override
        public void closeConnection() {
            // BaseInputConnection can finish composition while closing. Invalidate first.
            if (editor == this)
                editor = null;
            getEditable().clear();
            super.closeConnection();
        }
        @Override
        public boolean beginBatchEdit() {
            if (!valid())
                return false;
            ++batchDepth;
            return true;
        }
        @Override
        public boolean endBatchEdit() {
            if (!valid() || batchDepth == 0)
                return false;
            if (--batchDepth == 0 && finishing)
                finishComposingText();
            return batchDepth > 0;
        }
        private void compose(CharSequence value, int start, int end) {
            finishing = false;
            Editable buffer = getEditable();
            removeComposingSpans(buffer);
            buffer.replace(0, buffer.length(), value.toString());
            int len = buffer.length();
            if (len > 0)
                setComposingSpans(buffer);
            Selection.setSelection(buffer, start, end);
            manager.updateSelection(PcIme.this, start, end, len == 0 ? -1 : 0, len == 0 ? -1 : len);
        }
        @Override
        public boolean setComposingText(CharSequence value, int cursor) {
            if (!valid())
                return false;
            int position = cursor > 0 ? value.length() : 0;
            compose(value, position, position);
            return true;
        }
        @Override
        public boolean finishComposingText() {
            if (!valid())
                return false;
            if (getEditable().length() == 0)
                return true;
            // Some keyboards finish the preedit and replace it with the
            // chosen candidate in one batch. Send only the final value.
            if (batchDepth > 0) {
                finishing = true;
                return true;
            }
            return commitText(getEditable().toString(), 1);
        }
        @Override
        public boolean commitText(CharSequence value, int cursor) {
            if (!valid())
                return false;
            if (value.length() > 4096) {
                compose("", 0, 0);
                ui.toast("文字过长，请分段输入");
                return false;
            }
            String text = value.toString();
            compose("", 0, 0);
            if (text.equals("\n") || text.equals("\r") || text.equals("\r\n"))
                return tap(13);
            // The host accepts 1024 UTF-16 units per text event.
            for (int start = 0; start < text.length();) {
                int end = Math.min(text.length(), start + 1024);
                if (end < text.length() && Character.isHighSurrogate(text.charAt(end - 1)))
                    --end;
                session.send("op", "text", "text", text.substring(start, end));
                start = end;
            }
            return true;
        }
        private boolean tap(int code) {
            if (!valid())
                return false;
            ui.touch.combo(new int[] {code});
            return true;
        }
        @Override
        public boolean deleteSurroundingText(int before, int after) {
            return delete(before, after, false);
        }
        @Override
        public boolean deleteSurroundingTextInCodePoints(int before, int after) {
            return delete(before, after, true);
        }
        private boolean delete(int before, int after, boolean points) {
            if (!valid() || before < 0 || after < 0)
                return false;
            String pending = getEditable().toString();
            if (!pending.isEmpty()) {
                int a = Selection.getSelectionStart(getEditable()), b = Selection.getSelectionEnd(getEditable());
                int left = Math.min(a, b), right = Math.max(a, b), len = pending.length();
                if (left < 0 || right > len)
                    return false;
                int start = points ? pending.offsetByCodePoints(left, -Math.min(before, pending.codePointCount(0, left)))
                                   : left - Math.min(before, left);
                int end = points ? pending.offsetByCodePoints(right, Math.min(after, pending.codePointCount(right, len)))
                                 : right + Math.min(after, len - right);
                if (start > 0 && start < left && Character.isLowSurrogate(pending.charAt(start)))
                    --start;
                if (end < len && end > right && Character.isLowSurrogate(pending.charAt(end)))
                    ++end;
                compose(pending.substring(0, start) + pending.substring(left, right) + pending.substring(end),
                        start + (a - left), start + (b - left));
                return true;
            }
            // We do not know the remote text or selection. Never expand an IME
            // request to clear its entire buffer into an unbounded run of keys.
            if (before > 32 || after > 32)
                return false;
            for (int i = 0; i < before; i++)
                tap(8);
            for (int i = 0; i < after; i++)
                tap(46);
            return true;
        }
        @Override
        public boolean performEditorAction(int action) {
            return (getEditable().length() == 0 || commitText(getEditable().toString(), 1)) && tap(13);
        }
        @Override
        public boolean sendKeyEvent(KeyEvent e) {
            if (!valid())
                return false;
            if (e.getAction() == KeyEvent.ACTION_UP)
                return true;
            if (e.getAction() == KeyEvent.ACTION_MULTIPLE && e.getCharacters() != null)
                return commitText(e.getCharacters(), 1);
            if (e.getAction() != KeyEvent.ACTION_DOWN)
                return false;
            switch (e.getKeyCode()) {
            case KeyEvent.KEYCODE_DEL:
                return deleteSurroundingText(1, 0);
            case KeyEvent.KEYCODE_FORWARD_DEL:
                return deleteSurroundingText(0, 1);
            case KeyEvent.KEYCODE_ENTER:
            case KeyEvent.KEYCODE_NUMPAD_ENTER:
                return performEditorAction(EditorInfo.IME_ACTION_NONE);
            case KeyEvent.KEYCODE_TAB:
                return tap(9);
            case KeyEvent.KEYCODE_DPAD_LEFT: return tap(37);
            case KeyEvent.KEYCODE_DPAD_UP: return tap(38);
            case KeyEvent.KEYCODE_DPAD_RIGHT: return tap(39);
            case KeyEvent.KEYCODE_DPAD_DOWN: return tap(40);
            case KeyEvent.KEYCODE_BACK:
                close();
                return true;
            default:
                int unicode = e.getUnicodeChar();
                return unicode > 0 && commitText(new String(Character.toChars(unicode)), 1);
            }
        }
    }
}
