package net.clearphone.mirror;

import android.graphics.*;
import android.util.TypedValue;
import android.view.*;
import android.widget.*;
import static net.clearphone.mirror.PlatinumUi.*;

// A single visible group at a time. The session and its grant own every command.
final class PcControls {
    private final PcActivity ui;
    private final LinearLayout body;
    private PcLink session;
    private String group = "";

    PcControls(PcActivity owner) {
        ui = owner;
        body = ui.bar;
    }
    void reset(PcLink pc) {
        session = pc;
        group = "";
        body.removeAllViews();
        if (pc != null && ui.menu.isShown())
            render("");
    }
    void toggle() {
        ui.ime.close();
        ui.touch.release();
        if (ui.menu.isShown()) {
            dismiss();
            return;
        }
        if (session != null)
            render("");
        ui.mouse.hide();
        ui.shade.setVisibility(View.VISIBLE);
        ui.menu.setVisibility(View.VISIBLE);
        ui.updateGameSwitch();
    }
    void dismiss() {
        ui.hideMenu();
        ui.mouse.show(ui.mouse.expanded);
    }
    void back() {
        if (!group.isEmpty())
            render("");
        else
            dismiss();
    }
    private boolean current(PcLink pc) {
        return pc != null && ui.link == pc && session == pc && ui.menu.isShown() &&
               !ui.isInPictureInPictureMode() && !ui.touch.editing;
    }
    private Runnable command(boolean writable, Runnable run) {
        PcLink pc = session;
        return () -> {
            if (!current(pc) || (writable && !pc.control))
                return;
            dismiss();
            ui.touch.release();
            run.run();
            ui.mouse.place();
        };
    }
    private void render(String name) {
        group = name;
        body.removeAllViews();
        ui.menu.scrollTo(0, 0);
        PcLink pc = session;
        LinearLayout header = row(44);
        if (name.isEmpty()) {
            TextView title = text(pc.control ? "电脑直控" : "仅观看", 17, INK);
            title.setGravity(Gravity.START | Gravity.CENTER_VERTICAL);
            title.setPadding(ui.d(6), 0, 0, 0);
            add(header, title, 2);
        } else {
            TextView title = text("‹  " + name, 16, INK);
            title.setContentDescription("返回操作菜单");
            title.setOnClickListener(v -> back());
            title.setGravity(Gravity.START | Gravity.CENTER_VERTICAL);
            title.setPadding(ui.d(6), 0, 0, 0);
            add(header, title, 2);
        }
        item(header, "断开", RED, RED_SOFT, command(false, () -> ui.stop("已主动断开")));
        if (!pc.control || name.equals("画面")) {
            LinearLayout display = row(52);
            button(display, "切换屏幕", false, () -> ui.screens(pc));
            button(display, "重置缩放", false, ui.touch::reset);
            LinearLayout view = row(52);
            button(view, "性能统计", false, () -> ui.stats.setVisibility(ui.stats.isShown() ? View.GONE : View.VISIBLE));
            button(view, "小窗观看", false, ui::smallWindow);
        } else if (name.equals("操控")) {
            LinearLayout input = row(52);
            button(input, "操控设置", true, ui::inputSettings);
            button(input, "快捷键栏", true, () -> ui.quickBar.setVisibility(ui.quickBar.isShown() ? View.GONE : View.VISIBLE));
            LinearLayout clicks = row(52);
            button(clicks, "鼠标右键", true, () -> ui.touch.click(1));
            button(clicks, "滚轮 ↑", true, () -> pc.send("op", "scroll", "k", 120));
            button(clicks, "滚轮 ↓", true, () -> pc.send("op", "scroll", "k", -120));
        } else if (name.equals("游戏")) {
            LinearLayout game = row(52);
            button(game, "拖动游戏按键", true, ui::editKeys);
            button(game, "编辑键位", true, ui::mapping);
            LinearLayout pointer = row(52);
            button(pointer, "捕获游戏鼠标", true, ui::capture);
            button(pointer, "操控设置", true, ui::inputSettings);
        } else if (name.equals("工具")) {
            LinearLayout files = row(52);
            button(files, "发送文件", true, () -> ui.choose(2, false, ""));
            button(files, "中文输入", true, ui::textInput);
            if (pc.clip || pc.mic) {
                LinearLayout devices = row(52);
                if (pc.clip)
                    button(devices, ui.syncing ? "关闭剪贴板同步" : "开启剪贴板同步", true, ui::syncClipboard);
                if (pc.mic)
                    button(devices, ui.recording ? "关闭麦克风" : "开启麦克风", true, ui::toggleMic);
            }
        } else {
            LinearLayout modes = row(46);
            String[] names = {"直接触控", "相对鼠标", "游戏视角"};
            for (int i = 0; i < names.length; i++) {
                final int mode = i;
                boolean active = mode == ui.touch.mode;
                item(modes, names[i], active ? SURFACE : MUTED, active ? GRAPHITE : SHELF,
                     command(true, () -> ui.mode(mode))).setSelected(active);
            }
            LinearLayout keys = row(56);
            primary(keys, "电脑按键", 0, () -> ui.openKeys(false));
            primary(keys, "快捷键", 1, () -> ui.openKeys(true));
            LinearLayout mouse = row(56);
            primary(mouse, "虚拟鼠标", 2, () -> ui.expandMouse());
            primary(mouse, "中文输入", 3, ui::textInput);
            LinearLayout categories = row(48);
            for (String child : new String[] {"操控", "游戏", "画面", "工具"})
                item(categories, child, INK, RECESS, () -> {
                    if (current(pc) && pc.control)
                        render(child);
                });
        }
    }
    private LinearLayout row(int height) {
        LinearLayout line = new LinearLayout(ui);
        body.addView(line, -1, ui.d(height));
        return line;
    }
    private TextView text(String title, int size, int color) {
        TextView v = new TextView(ui);
        v.setText(title);
        v.setTextColor(color);
        v.setTypeface(Typeface.DEFAULT_BOLD);
        v.setGravity(Gravity.CENTER);
        v.setMaxLines(1);
        v.setAutoSizeTextTypeUniformWithConfiguration(10, size, 1, TypedValue.COMPLEX_UNIT_SP);
        return v;
    }
    private void add(LinearLayout line, View v, float weight) {
        LinearLayout.LayoutParams p = new LinearLayout.LayoutParams(0, -1, weight);
        int gap = ui.d(3);
        p.setMargins(gap, gap, gap, gap);
        line.addView(v, p);
    }
    private TextView item(LinearLayout line, String label, int color, int bg, Runnable run) {
        TextView v = text(label, 14, color);
        v.setBackground(surfaceRipple(ui, round(ui, bg, 12, bg == SURFACE ? HAIR : 0), 12, bg == GRAPHITE));
        v.setOnClickListener(view -> {
            if (view.isShown())
                run.run();
        });
        add(line, v, 1);
        return v;
    }
    private void button(LinearLayout line, String title, boolean write, Runnable run) {
        item(line, title, INK, SURFACE, command(write, run));
    }
    private void primary(LinearLayout line, String label, int icon, Runnable run) {
        TextView v = item(line, label, INK, SURFACE, command(true, run));
        v.setCompoundDrawablePadding(ui.d(4));
        v.setPaddingRelative(ui.d(8), 0, ui.d(6), 0);
        v.setCompoundDrawablesRelativeWithIntrinsicBounds(new Symbol(icon, ui.d(21)), null, null, null);
    }
    private static final class Symbol extends android.graphics.drawable.Drawable {
        private final int id, size;
        private final Paint pen = new Paint(Paint.ANTI_ALIAS_FLAG);
        Symbol(int icon, int pixels) {
            id = icon;
            size = pixels;
            pen.setColor(id == 1 ? COPPER : MUTED);
            pen.setStyle(Paint.Style.STROKE);
            pen.setStrokeCap(Paint.Cap.ROUND);
            pen.setStrokeJoin(Paint.Join.ROUND);
            pen.setStrokeWidth(1.7f);
        }
        public int getIntrinsicWidth() { return size; }
        public int getIntrinsicHeight() { return size; }
        public int getOpacity() { return PixelFormat.TRANSLUCENT; }
        public void setAlpha(int a) { pen.setAlpha(a); }
        public void setColorFilter(ColorFilter filter) { pen.setColorFilter(filter); }
        public void draw(Canvas c) {
            c.save();
            c.translate(getBounds().left, getBounds().top);
            c.scale(size / 24f, size / 24f);
            if (id == 0) {
                c.drawRoundRect(1.5f, 5, 22.5f, 19, 3, 3, pen);
                for (int x = 6; x <= 18; x += 4)
                    for (int y = 9; y < 14; y += 3)
                        c.drawPoint(x, y, pen);
                c.drawLine(8, 15.5f, 16, 15.5f, pen);
            } else if (id == 1) {
                Path path = new Path();
                path.moveTo(14, 2);
                path.lineTo(4, 14);
                path.lineTo(11, 14);
                path.lineTo(10, 22);
                path.lineTo(20, 10);
                path.lineTo(13, 10);
                path.close();
                c.drawPath(path, pen);
            } else if (id == 2) {
                c.drawRoundRect(5, 2, 19, 22, 7, 7, pen);
                c.drawLine(12, 6, 12, 10, pen);
            } else {
                c.drawLine(5, 5, 19, 5, pen);
                c.drawLine(5, 5, 5, 8, pen);
                c.drawLine(19, 5, 19, 8, pen);
                c.drawLine(12, 5, 12, 20, pen);
                c.drawLine(9, 20, 15, 20, pen);
            }
            c.restore();
        }
    }
}
