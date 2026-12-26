package net.clearphone.mirror;

import android.graphics.Typeface;
import android.graphics.drawable.StateListDrawable;
import android.util.TypedValue;
import android.view.*;
import android.widget.*;
import java.util.ArrayList;
import static net.clearphone.mirror.PlatinumUi.*;

// Anchored above or below the stream. Every finger retains its own key until lift or cancellation.
final class PcKeyPanel extends LinearLayout {
    private final PcActivity ui;
    private final ArrayList<Cap> held = new ArrayList<>();
    private final ArrayList<View> contacts = new ArrayList<>();
    private PcLink session;
    private int page;
    private boolean top;

    PcKeyPanel(PcActivity owner) {
        super(owner);
        ui = owner;
        setOrientation(VERTICAL);
        setMotionEventSplittingEnabled(true);
        setClickable(true);
        setElevation(ui.d(9));
        setBackground(round(ui, SHELF, 20, HAIR_STRONG));
        int p = ui.d(6);
        setPadding(p, p, p, p);
        setVisibility(GONE);
    }
    @Override
    protected void onMeasure(int width, int height) {
        int w = Math.min(MeasureSpec.getSize(width), ui.d(544));
        int h = Math.min(MeasureSpec.getSize(height), ui.d(page == 1 ? 302 : page == 3 ? 286 : 258));
        super.onMeasure(MeasureSpec.makeMeasureSpec(w, MeasureSpec.EXACTLY),
                        MeasureSpec.makeMeasureSpec(h, MeasureSpec.EXACTLY));
    }
    private boolean usable() {
        return session != null && ui.link == session && session.control && isShown() &&
               !ui.isInPictureInPictureMode() && !ui.touch.editing;
    }
    void show(boolean shortcuts) {
        session = ui.link;
        setVisibility(VISIBLE);
        render(shortcuts ? 3 : 0);
    }
    void hide() {
        clearHeld();
        session = null;
        setVisibility(GONE);
    }
    void clearHeld() {
        for (View tile : contacts)
            tile.setPressed(false);
        contacts.clear();
        cancelPendingInputEvents();
        for (Cap cap : held) {
            cap.finger = -1;
            cap.setPressed(false);
        }
        held.clear();
    }
    // A second finger can move or dismiss the panel before the first finger lifts.
    // Dispatch only the tap that began on this page, before any subsequent layout.
    private void onTap(View tile, Runnable run) {
        tile.setClickable(true);
        tile.setFocusable(true);
        tile.setOnClickListener(v -> {
            if (usable() && v.isShown())
                run.run();
        });
        tile.setOnTouchListener((v, e) -> {
            int action = e.getActionMasked();
            if (action == MotionEvent.ACTION_DOWN) {
                contacts.add(v);
                v.setPressed(true);
            } else if (contacts.contains(v)) {
                boolean inside = e.getX() >= 0 && e.getY() >= 0 && e.getX() < v.getWidth() &&
                                 e.getY() < v.getHeight();
                if (!inside || action == MotionEvent.ACTION_CANCEL || action == MotionEvent.ACTION_POINTER_DOWN ||
                    action == MotionEvent.ACTION_UP) {
                    contacts.remove(v);
                    v.setPressed(false);
                    if (inside && action == MotionEvent.ACTION_UP &&
                        (e.getFlags() & MotionEvent.FLAG_CANCELED) == 0)
                        v.performClick();
                }
            }
            return true;
        });
    }
    private void flip() {
        ui.touch.release();
        top = !top;
        FrameLayout.LayoutParams p = (FrameLayout.LayoutParams)getLayoutParams();
        p.gravity = Gravity.CENTER_HORIZONTAL | (top ? Gravity.TOP : Gravity.BOTTOM);
        setLayoutParams(p);
    }
    private LinearLayout row() {
        LinearLayout line = new LinearLayout(ui);
        line.setMotionEventSplittingEnabled(true);
        addView(line, new LayoutParams(-1, 0, 1));
        return line;
    }
    private void add(LinearLayout line, View view, float weight) {
        LayoutParams p = new LayoutParams(0, -1, weight);
        int gap = dp(ui, 1.8f);
        p.setMargins(gap, gap, gap, gap);
        line.addView(view, p);
    }
    private void style(TextView v, String title, int size, int color) {
        v.setGravity(Gravity.CENTER);
        v.setIncludeFontPadding(false);
        v.setText(title);
        v.setTextColor(color);
        v.setTypeface(Typeface.DEFAULT_BOLD);
        v.setMaxLines(1);
        v.setPadding(ui.d(1), 0, ui.d(1), 0);
        v.setAutoSizeTextTypeUniformWithConfiguration(9, size, 1, TypedValue.COMPLEX_UNIT_SP);
    }
    private void tab(LinearLayout line, String title, String description, boolean selected, float weight,
                     Runnable run) {
        TextView v = new TextView(ui);
        style(v, title, weight < 1 ? 20 : 14, selected ? SURFACE : MUTED);
        v.setSelected(selected);
        v.setContentDescription(description);
        v.setBackground(surfaceRipple(ui, selected ? obsidian(ui, 12) : round(ui, 0, 12, 0), 12, selected));
        onTap(v, run);
        add(line, v, weight);
    }
    private void render(int selected) {
        ui.touch.release();
        page = selected;
        removeAllViews();
        LinearLayout tabs = new LinearLayout(ui);
        addView(tabs, -1, ui.d(43));
        String[] names = {"常用键", "字母", "F 键", "快捷键"};
        for (int i = 0; i < names.length; ++i) {
            final int target = i;
            tab(tabs, names[i], names[i], i == page, i == 0 || i == 3 ? 1.35f : 1f, () -> render(target));
        }
        tab(tabs, "⇅", "上下移动按键面板", false, .84f, this::flip);
        tab(tabs, "×", "收起按键面板", false, .84f, ui::closeKeys);
        if (page == 0) {
            keys(row(), "Esc Tab 退格 Del Enter", 27, 9, 8, 46, 13);
            keys(row(), "Home End PgUp PgDn 空格", 36, 35, 33, 34, 32);
            modifiers();
            keys(row(), "← ↑ ↓ →", 37, 38, 40, 39);
        } else if (page == 1) {
            letters("1234567890");
            letters("QWERTYUIOP");
            letters("ASDFGHJKL");
            LinearLayout lower = letters("ZXCVBNM");
            add(lower, new Cap("⌫", 8), 1.45f);
            keys(row(), "Ctrl Shift Alt Win 空格 Enter", 17, 16, 18, 91, 32, 13);
        } else if (page == 2) {
            keys(row(), "F1 F2 F3 F4", 112, 113, 114, 115);
            keys(row(), "F5 F6 F7 F8", 116, 117, 118, 119);
            keys(row(), "F9 F10 F11 F12", 120, 121, 122, 123);
            modifiers();
        } else {
            LinearLayout edit = row();
            shortcut(edit, "复制", "Ctrl+C", 17, 67);
            shortcut(edit, "粘贴", "Ctrl+V", 17, 86);
            shortcut(edit, "剪切", "Ctrl+X", 17, 88);
            LinearLayout actions = row();
            shortcut(actions, "撤销", "Ctrl+Z", 17, 90);
            shortcut(actions, "全选", "Ctrl+A", 17, 65);
            shortcut(actions, "保存", "Ctrl+S", 17, 83);
            LinearLayout windows = row();
            shortcut(windows, "切换窗口", "Alt+Tab", 18, 9);
            shortcut(windows, "显示桌面", "Win+D", 91, 68);
            shortcut(windows, "文件管理", "Win+E", 91, 69);
            LinearLayout nav = row();
            shortcut(nav, "查找", "Ctrl+F", 17, 70);
            shortcut(nav, "新标签页", "Ctrl+T", 17, 84);
            shortcut(nav, "恢复标签页", "Ctrl+Shift+T", 17, 16, 84);
        }
    }
    private void modifiers() {
        keys(row(), "Ctrl Shift Alt Win", 17, 16, 18, 91);
    }
    private void keys(LinearLayout line, String names, int... codes) {
        String[] labels = names.split(" ");
        for (int i = 0; i < labels.length; i++)
            add(line, new Cap(labels[i], codes[i]), 1);
    }
    private LinearLayout letters(String chars) {
        LinearLayout line = row();
        for (char c : chars.toCharArray())
            add(line, new Cap(String.valueOf(c), c), 1);
        return line;
    }
    private void shortcut(LinearLayout line, String label, String combo, int... keys) {
        LinearLayout tile = ui.column();
        tile.setBackground(surfaceRipple(ui, round(ui, SURFACE, 12, HAIR), 12, false));
        tile.setContentDescription(label + " " + combo);
        tile.setPadding(0, ui.d(4), 0, ui.d(4));
        TextView title = new TextView(ui), sub = new TextView(ui);
        style(title, label, 14, INK);
        style(sub, combo, 11, MUTED);
        sub.setTypeface(Typeface.DEFAULT);
        tile.addView(title, new LayoutParams(-1, 0, 1.22f));
        tile.addView(sub, new LayoutParams(-1, 0, 1));
        onTap(tile, () -> ui.touch.combo(keys));
        add(line, tile, 1);
    }
    private final class Cap extends TextView {
        final int code;
        int finger = -1;
        Cap(String label, int vk) {
            super(PcKeyPanel.this.ui);
            code = vk;
            boolean modifier = vk == 16 || vk == 17 || vk == 18 || vk == 91;
            style(this, label, vk >= 37 && vk <= 40 ? 22 : 15, INK);
            setContentDescription("电脑按键 " + label);
            setClickable(true);
            setFocusable(true);
            StateListDrawable bg = new StateListDrawable();
            bg.addState(new int[]{android.R.attr.state_pressed}, round(ui, 0xffffe6b3, 11, COPPER_BORDER));
            bg.addState(new int[]{}, round(ui, modifier ? 0xffdfe4ed : SURFACE, 11, HAIR));
            setBackground(bg);
        }
        @Override
        public boolean performClick() {
            super.performClick();
            if (usable() && isShown())
                ui.touch.combo(new int[] {code});
            return true;
        }
        @Override
        public boolean onTouchEvent(MotionEvent e) {
            int a = e.getActionMasked();
            if (a == MotionEvent.ACTION_DOWN && usable()) {
                finger = e.getPointerId(0);
                held.add(this);
                setPressed(true);
                ui.touch.panelKey(code, true);
            } else if (finger >= 0 && (a == MotionEvent.ACTION_CANCEL || a == MotionEvent.ACTION_UP ||
                        (a == MotionEvent.ACTION_POINTER_UP && e.getPointerId(e.getActionIndex()) == finger))) {
                finger = -1;
                setPressed(false);
                held.remove(this);
                ui.touch.panelKey(code, false);
            }
            return true;
        }
    }
}
