package net.clearphone.mirror;

import android.graphics.*;
import static net.clearphone.mirror.PlatinumUi.*;

// Coordinates match the hit areas in PcMouse, independent of the user's scale.
final class PcMouseSkin {
    static final int WIDTH = 158, HEIGHT = 249;
    private final Paint p = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Path path = new Path();
    private final RectF bounds = new RectF();
    private final Shader body = gradient(0, HEIGHT, 0xfffdfefe, 0xffe2e6ed);
    private final Shader button = gradient(5, 76, 0xffffffff, 0xffedf0f5);
    private final Shader track = gradient(80, 150, 0xffdce2eb, 0xfff0f3f8);
    private final Shader wheel = gradient(21, 59, 0xff535d6c, 0xff19202a);
    private final Shader tools = gradient(154, 200, SURFACE, LIGHT);
    private final Typeface medium = Typeface.create("sans-serif-medium", Typeface.NORMAL);
    private static Shader gradient(float top, float bottom, int a, int b) {
        return new LinearGradient(0, top, 0, bottom, a, b, Shader.TileMode.CLAMP);
    }
    private void brush(int color, float stroke) {
        p.setStyle(stroke == 0 ? Paint.Style.FILL : Paint.Style.STROKE);
        p.setStrokeWidth(stroke);
        p.setStrokeCap(Paint.Cap.ROUND);
        p.setColor(color);
    }
    private void box(Canvas c, float x, float y, float w, float h, float r, int color) {
        brush(color, 0);
        c.drawRoundRect(x, y, x + w, y + h, r, r, p);
    }
    private void label(Canvas c, String text, float x, float y, float size, int color) {
        brush(color, 0);
        p.setTypeface(medium);
        p.setTextSize(size);
        p.setTextAlign(Paint.Align.CENTER);
        c.drawText(text, x, y - (p.ascent() + p.descent()) * .5f, p);
    }
    private void icon(Canvas c, float x, float y, int color, int side) {
        brush(color, 1.8f);
        c.drawRoundRect(x - 8, y - 11, x + 8, y + 11, 8, 8, p);
        if (side == 0) {
            c.drawLine(x, y - 6, x, y - 2, p);
            return;
        }
        c.save();
        c.clipRect(x - 8, y - 11, x + 8, y - 1);
        c.clipRect(side < 0 ? x - 8 : x, y - 11, side < 0 ? x : x + 8, y);
        box(c, x - 8, y - 11, 16, 22, 8, color);
        c.restore();
        brush(color, 1.25f);
        c.drawLine(x - 7, y - 1, x + 7, y - 1, p);
    }
    private void chevron(Canvas c, float x, float y, float size, int direction, int color) {
        brush(color, 1.9f);
        path.rewind();
        path.moveTo(x - size, y);
        path.lineTo(x, y + direction * size * .84f);
        path.lineTo(x + size, y);
        c.drawPath(path, p);
    }
    private static boolean on(int flags, int id) {
        return (flags & (1 << id)) != 0;
    }
    private void tool(Canvas c, int kind, boolean pressed, float x, String title) {
        c.save();
        c.translate(x, 168);
        int ink = pressed ? SURFACE : MUTED;
        if (kind == PcMouse.KEYS) {
            brush(ink, 1.5f);
            c.drawRoundRect(-10, -7, 10, 7, 3, 3, p);
            c.drawLine(-4, 3.5f, 4, 3.5f, p);
            brush(ink, 0);
            for (int col = -2; col <= 2; col++) {
                c.drawCircle(col * 3.3f, -3.5f, .85f, p);
                c.drawCircle(col * 3.3f, 0, .85f, p);
            }
        } else if (kind == PcMouse.SHORTCUTS) {
            brush(pressed ? SURFACE : COPPER, 0);
            path.rewind();
            path.moveTo(4, -9);
            path.lineTo(-6.5f, 1.5f);
            path.lineTo(-1, 1.5f);
            path.lineTo(-4, 9);
            path.lineTo(6.5f, -1.5f);
            path.lineTo(1, -1.5f);
            path.close();
            c.drawPath(path, p);
        } else {
            brush(ink, 1.8f);
            c.drawLine(-9, -6, 3, -6, p);
            c.drawLine(-3, -6, -3, 6, p);
            c.drawLine(-5.5f, 6, -.5f, 6, p);
            brush(ink, 1.4f);
            c.drawLine(8, -7, 8, 7, p);
            c.drawLine(6, -7, 10, -7, p);
            c.drawLine(6, 7, 10, 7, p);
        }
        label(c, title, 0, 19, 12, pressed ? SURFACE : GRAPHITE_TOP);
        c.restore();
    }
    private void toolRow(Canvas c, int flags) {
        boolean keys = on(flags, PcMouse.KEYS), shortcuts = on(flags, PcMouse.SHORTCUTS);
        boolean input = on(flags, PcMouse.INPUT);
        box(c, 5, 155, 148, 46, 14, HAIR);
        bounds.set(5, 154, 153, 200);
        brush(SURFACE, 0);
        p.setShader(tools);
        c.drawRoundRect(bounds, 14, 14, p);
        p.setShader(null);
        brush(HAIR_STRONG, 1);
        c.drawLine(51, 164, 51, 190, p);
        c.drawLine(107, 164, 107, 190, p);
        if (keys || shortcuts || input) {
            c.save();
            path.rewind();
            path.addRoundRect(bounds, 14, 14, Path.Direction.CW);
            c.clipPath(path);
            brush(GRAPHITE_TOP, 0);
            if (keys)
                c.drawRect(5, 154, 51, 200, p);
            if (shortcuts)
                c.drawRect(51, 154, 107, 200, p);
            if (input)
                c.drawRect(107, 154, 153, 200, p);
            c.restore();
        }
        tool(c, PcMouse.KEYS, keys, 28, "按键");
        tool(c, PcMouse.SHORTCUTS, shortcuts, 79, "快捷键");
        tool(c, PcMouse.INPUT, input, 130, "输入");
    }
    private void bottomRow(Canvas c, int flags, boolean dragging) {
        boolean swap = !dragging && on(flags, PcMouse.SWAP);
        boolean fold = !dragging && on(flags, PcMouse.FOLD);
        if (swap)
            box(c, 10, 205, 37, 35, 16, GRAPHITE_TOP);
        int ink = swap ? SURFACE : MUTED;
        c.save();
        c.translate(28.5f, 214);
        brush(ink, 1.6f);
        for (int i = 0; i < 2; i++) {
            c.drawLine(-8, -3, 8, -3, p);
            c.drawLine(8, -3, 4.5f, -6.5f, p);
            c.drawLine(8, -3, 4.5f, .5f, p);
            c.rotate(180);
        }
        c.restore();
        label(c, "换边", 28.5f, 230, 11.5f, ink);

        box(c, 50, 206, 60, 35, 15, HAIR);
        box(c, 50, 205, 60, 35, 15, dragging ? GRAPHITE_TOP : SHELL);
        brush(dragging ? 0xfff4ce89 : FAINT, 0);
        for (int col = 0; col < 5; col++)
            for (int row = 0; row < 2; row++)
                c.drawCircle(70 + col * 5, 212 + row * 4.5f, 1.35f, p);
        label(c, "拖动", 80, 230, 11.5f, dragging ? SURFACE : GRAPHITE_TOP);

        if (fold)
            box(c, 112, 205, 36, 35, 16, GRAPHITE_TOP);
        ink = fold ? SURFACE : MUTED;
        chevron(c, 130, 212, 6, 1, ink);
        label(c, "收起", 130, 230, 11.5f, ink);
    }
    void draw(Canvas c, float unit, boolean expanded, int flags, int mode, float offset) {
        c.save();
        c.scale(unit, unit);
        if (!expanded) {
            boolean hit = on(flags, PcMouse.OPEN);
            box(c, 0, 0, 46, 46, 23, hit ? INK : SHELL);
            brush(hit ? 0x40ffffff : HAIR_STRONG, 1);
            c.drawCircle(23, 23, 22, p);
            icon(c, 23, 23, hit ? SURFACE : GRAPHITE, 0);
            if (mode == 1) {
                brush(0xffaf7933, 0);
                c.drawCircle(36, 11, 3, p);
            }
            c.restore();
            return;
        }

        bounds.set(.5f, .5f, WIDTH - .5f, HEIGHT - .5f);
        path.rewind();
        path.addRoundRect(bounds, 39, 39, Path.Direction.CW);
        brush(SURFACE, 0);
        p.setShader(body);
        c.drawPath(path, p);
        p.setShader(null);
        brush(0xcfffffff, 1);
        c.drawPath(path, p);
        c.save();
        bounds.set(4, 4, 154, 77);
        path.rewind();
        path.addRoundRect(bounds, CORNERS, Path.Direction.CW);
        c.clipPath(path);
        for (int side = 0; side < 2; side++) {
            boolean pressed = on(flags, side == 0 ? PcMouse.LEFT : PcMouse.RIGHT);
            int x = side == 0 ? 34 : 124;
            brush(pressed ? GRAPHITE_TOP : SURFACE, 0);
            if (!pressed)
                p.setShader(button);
            c.drawRect(side == 0 ? 4 : 79, 4, side == 0 ? 79 : 154, 77, p);
            p.setShader(null);
            icon(c, x, 31, pressed ? SURFACE : MUTED, side == 0 ? -1 : 1);
            label(c, side == 0 ? "左键" : "右键", x, 57, 13, pressed ? SURFACE : INK);
        }
        brush(HAIR_STRONG, 1);
        c.drawLine(79, 4, 79, 77, p);
        c.restore();

        boolean scrolling = on(flags, PcMouse.WHEEL);
        box(c, 60, 5, 38, 70, 18, scrolling ? 0xffd5dce6 : 0xffe6eaf0);
        chevron(c, 79, 15, 4, -1, MUTED);
        chevron(c, 79, 65, 4, 1, MUTED);
        brush(SURFACE, 0);
        p.setShader(wheel);
        c.drawRoundRect(68, 21, 90, 59, 10, 10, p);
        p.setShader(null);
        brush(scrolling ? SURFACE : 0x90ffffff, 1.25f);
        for (int i = -2; i <= 2; i++) {
            float y = 40 + 4.8f * (i - offset);
            c.drawLine(74, y, 84, y, p);
        }

        boolean pad = on(flags, PcMouse.PAD);
        brush(SURFACE, 0);
        p.setShader(track);
        c.drawRoundRect(5, 80, 153, 150, 15, 15, p);
        p.setShader(null);
        if (pad) {
            box(c, 5, 80, 148, 70, 15, COPPER_SOFT);
            brush(COPPER_BORDER, 1.25f);
            c.drawRoundRect(5.75f, 80.75f, 152.25f, 149.25f, 14.25f, 14.25f, p);
        }
        for (int i = 0; i < 2; i++)
            for (int col = 0; col < 3; col++)
                for (int row = 0; row < 4; row++) {
                    brush(0x384e5563, 0);
                    c.drawCircle(21 + 104 * i + col * 6, 105 + row * 6, 1.1f, p);
                }
        int ink = pad ? INK : MUTED;
        c.save();
        c.translate(79, 105);
        for (int i = 0; i < 4; ++i) {
            chevron(c, 0, pad ? -8 : -6, 4, -1, ink);
            c.rotate(90);
        }
        brush(pad ? COPPER : ink, 0);
        c.drawCircle(0, 0, pad ? 3.3f : 2.3f, p);
        c.restore();
        label(c, "移动指针", 79, 131, 12, ink);
        // Once the panel starts moving, the grip takes over the press feedback.
        boolean dragging = on(flags, PcMouse.GRIP);
        toolRow(c, dragging ? 0 : flags);
        bottomRow(c, flags, dragging);
        c.restore();
    }
    private static final float[] CORNERS = {35, 35, 35, 35, 11, 11, 11, 11};
}
