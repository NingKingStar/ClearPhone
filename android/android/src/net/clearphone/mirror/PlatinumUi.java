package net.clearphone.mirror;

import android.content.Context;
import android.content.res.ColorStateList;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.RectF;
import android.graphics.drawable.Drawable;
import android.graphics.drawable.GradientDrawable;
import android.graphics.drawable.RippleDrawable;
import android.graphics.drawable.StateListDrawable;
import android.os.SystemClock;
import android.view.View;

final class PlatinumUi {
    static final int BG = 0xFFF1F3F7;
    static final int SHELL = 0xFFF6F7FA;
    static final int SHELF = 0xFFECEFF4;
    static final int SURFACE = 0xFFFFFFFF;
    static final int LIGHT = 0xFFF4F6FA;
    static final int SOFT = 0xFFF6F7FB;
    static final int RECESS = 0xFFE6E9F0;
    static final int INK = 0xFF12151C;
    static final int MUTED = 0xFF4E5563;
    static final int FAINT = 0xFF848B99;
    static final int HAIR = 0x1312151C;
    static final int HAIR_STRONG = 0x2412151C;
    static final int GRAPHITE = 0xFF12151C;
    static final int GRAPHITE_TOP = 0xFF21252F;
    static final int COPPER = 0xFF997126;
    static final int COPPER_SOFT = 0x16997126;
    static final int COPPER_BORDER = 0x47997126;
    static final int GREEN = 0xFF15803D;
    static final int GREEN_SOFT = 0x1415803D;
    static final int RED = 0xFFC2352C;
    static final int RED_SOFT = 0x14C2352C;
    static final int RED_BORDER = 0x47C2352C;
    static final int STAGE = 0xFF0A0B0E;
    static final int STAGE_TOP = 0xFF101217;
    static final int ON_DARK = 0xFFF3F4F6;
    static final int ON_DARK_MUTED = 0xFFA8AFBD;
    static final int DARK_HAIR = 0x14FFFFFF;
    static final int DARK_HAIR_STRONG = 0x24FFFFFF;

    static final int BUTTON_PRIMARY = 0;
    static final int BUTTON_SECONDARY = 1;
    static final int BUTTON_DANGER = 2;
    static final int BUTTON_GHOST = 3;

    private PlatinumUi() {
    }

    static int dp(Context context, float value) {
        return Math.round(value * context.getResources().getDisplayMetrics().density);
    }

    static GradientDrawable round(Context context, int color, int radius, int border) {
        GradientDrawable drawable = new GradientDrawable();
        drawable.setColor(color);
        drawable.setCornerRadius(dp(context, radius));
        if (border != 0) drawable.setStroke(dp(context, 1), border);
        return drawable;
    }

    static GradientDrawable roundTop(Context context, int color, int radius) {
        GradientDrawable drawable = new GradientDrawable();
        drawable.setColor(color);
        float r = dp(context, radius);
        drawable.setCornerRadii(new float[]{r, r, r, r, 0, 0, 0, 0});
        return drawable;
    }

    static GradientDrawable circle(Context context, int color, int border) {
        GradientDrawable drawable = new GradientDrawable();
        drawable.setShape(GradientDrawable.OVAL);
        drawable.setColor(color);
        if (border != 0) drawable.setStroke(dp(context, 1), border);
        return drawable;
    }

    static GradientDrawable obsidian(Context context, int radius) {
        GradientDrawable drawable = new GradientDrawable(
                GradientDrawable.Orientation.TOP_BOTTOM,
                new int[]{GRAPHITE_TOP, GRAPHITE});
        drawable.setCornerRadius(dp(context, radius));
        drawable.setStroke(dp(context, 1), 0x18FFFFFF);
        return drawable;
    }

    static Drawable surfaceRipple(Context context, Drawable normal, int radius, boolean lightRipple) {
        GradientDrawable mask = new GradientDrawable();
        mask.setCornerRadius(dp(context, radius));
        mask.setColor(Color.WHITE);
        return new RippleDrawable(
                ColorStateList.valueOf(lightRipple ? 0x30FFFFFF : 0x1812151C),
                normal, mask);
    }

    static Drawable buttonBackground(Context context, int style, boolean enabled) {
        int radius = 15;
        GradientDrawable normal;
        if (style == BUTTON_PRIMARY) {
            normal = obsidian(context, radius);
        } else if (style == BUTTON_DANGER) {
            normal = round(context, RED_SOFT, radius, RED_BORDER);
        } else if (style == BUTTON_GHOST) {
            normal = round(context, Color.TRANSPARENT, radius, 0);
        } else {
            normal = round(context, SURFACE, radius, HAIR_STRONG);
        }
        GradientDrawable disabled = round(context, RECESS, radius, HAIR);
        StateListDrawable states = new StateListDrawable();
        states.addState(new int[]{-android.R.attr.state_enabled}, disabled);
        states.addState(new int[]{}, normal);
        boolean lightRipple = style == BUTTON_PRIMARY;
        GradientDrawable mask = new GradientDrawable();
        mask.setCornerRadius(dp(context, radius));
        mask.setColor(Color.WHITE);
        return new RippleDrawable(
                ColorStateList.valueOf(lightRipple ? 0x38FFFFFF : 0x1812151C),
                states, mask);
    }

    static final class BrandMark extends View {
        private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
        private final int ink;

        BrandMark(Context context, int ink) {
            super(context);
            this.ink = ink;
            setImportantForAccessibility(IMPORTANT_FOR_ACCESSIBILITY_NO);
        }

        @Override
        protected void onDraw(Canvas canvas) {
            float s = Math.min(getWidth(), getHeight());
            float d = getResources().getDisplayMetrics().density;
            float ox = (getWidth() - s) / 2f;
            float oy = (getHeight() - s) / 2f;

            // Scheme B: Dual-Plane Mirror app mark
            // Rear PC monitor plane
            paint.setStyle(Paint.Style.FILL);
            paint.setColor(ink);
            RectF monitor = new RectF(ox + s * .32f, oy + s * .22f, ox + s * .92f, oy + s * .68f);
            canvas.drawRoundRect(monitor, s * .10f, s * .10f, paint);

            // Minimalist stand bar
            paint.setColor(ink & 0x00FFFFFF | 0x42000000);
            RectF stand = new RectF(ox + s * .52f, oy + s * .72f, ox + s * .74f, oy + s * .765f);
            canvas.drawRoundRect(stand, s * .025f, s * .025f, paint);

            // Subtle bridge bar & champagne bronze active sync dot on monitor
            paint.setColor(0x52FFFFFF);
            RectF bridge = new RectF(ox + s * .52f, oy + s * .435f, ox + s * .64f, oy + s * .465f);
            canvas.drawRoundRect(bridge, s * .015f, s * .015f, paint);
            paint.setColor(0xFFC5973D);
            canvas.drawCircle(ox + s * .755f, oy + s * .45f, s * .068f, paint);

            // Front frosted platinum phone plane
            RectF phone = new RectF(ox + s * .09f, oy + s * .28f, ox + s * .455f, oy + s * .84f);
            paint.setStyle(Paint.Style.FILL);
            paint.setColor(0xF5F7F9FC);
            canvas.drawRoundRect(phone, s * .09f, s * .09f, paint);
            paint.setStyle(Paint.Style.STROKE);
            paint.setStrokeWidth(Math.max(1f, 0.9f * d));
            paint.setColor(0x3812151C);
            canvas.drawRoundRect(phone, s * .09f, s * .09f, paint);

            // Phone speaker bar
            paint.setStyle(Paint.Style.FILL);
            paint.setColor(0x3612151C);
            RectF speaker = new RectF(ox + s * .205f, oy + s * .345f, ox + s * .34f, oy + s * .375f);
            canvas.drawRoundRect(speaker, s * .015f, s * .015f, paint);
        }
    }

    static final class RingStage extends View {
        private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
        private int accent = GREEN;

        RingStage(Context context) {
            super(context);
            setImportantForAccessibility(IMPORTANT_FOR_ACCESSIBILITY_NO);
        }

        void setAccent(int color) {
            if (accent != color) {
                accent = color;
                invalidate();
            }
        }

        @Override
        protected void onDraw(Canvas canvas) {
            float w = getWidth();
            float h = getHeight();
            float d = getResources().getDisplayMetrics().density;
            float cx = w / 2f;
            float cy = h / 2f;
            float outer = Math.min(w, h) * .44f;

            paint.setStyle(Paint.Style.FILL);
            paint.setColor(0x38FFFFFF);
            canvas.drawCircle(cx, cy, outer + 6 * d, paint);

            paint.setStyle(Paint.Style.STROKE);
            paint.setStrokeWidth(d);
            paint.setColor(0xCCFFFFFF);
            canvas.drawCircle(cx, cy, outer, paint);
            paint.setColor(HAIR_STRONG);
            canvas.drawCircle(cx, cy, outer * .74f, paint);
            paint.setColor(0x2E12151C);
            canvas.drawCircle(cx, cy, outer * .48f, paint);

            paint.setStrokeCap(Paint.Cap.ROUND);
            paint.setStrokeWidth(1.8f * d);
            paint.setColor(0x33FFFFFF);
            RectF ring = new RectF(cx - outer, cy - outer, cx + outer, cy + outer);
            canvas.drawArc(ring, 202, 136, false, paint);
            paint.setColor(accent);
            canvas.drawArc(ring, 222, 42, false, paint);

            paint.setStyle(Paint.Style.FILL);
            paint.setColor(SOFT);
            canvas.drawCircle(cx, cy, outer * .48f - 2 * d, paint);
        }
    }

    static final class AudioBars extends View {
        private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
        private boolean active;
        private int color = COPPER;
        private final Runnable tick = new Runnable() {
            @Override public void run() {
                if (!active || !isAttachedToWindow() || getVisibility() != View.VISIBLE) return;
                postInvalidateOnAnimation();
            }
        };

        AudioBars(Context context) {
            super(context);
            setImportantForAccessibility(IMPORTANT_FOR_ACCESSIBILITY_NO);
        }

        void setActive(boolean value, int barColor) {
            boolean changed = active != value || color != barColor;
            active = value;
            color = barColor;
            if (changed) {
                invalidate();
                if (active) post(tick);
            }
        }

        @Override
        protected void onAttachedToWindow() {
            super.onAttachedToWindow();
            if (active) postInvalidateOnAnimation();
        }

        @Override
        protected void onDraw(Canvas canvas) {
            float w = getWidth();
            float h = getHeight();
            float d = getResources().getDisplayMetrics().density;
            paint.setStyle(Paint.Style.FILL);
            paint.setColor(color);
            float gap = 4 * d;
            float barWidth = Math.max(2 * d, (w - gap * 2) / 3f);
            float phase = active ? (SystemClock.uptimeMillis() % 1200L) / 1200f : 0f;
            for (int i = 0; i < 3; i++) {
                float wave = (float) Math.sin((phase + i * 0.24f) * Math.PI * 2f);
                float height = active
                        ? h * (0.34f + 0.28f * Math.abs(wave))
                        : h * 0.24f;
                float left = i * (barWidth + gap);
                float top = (h - height) / 2f;
                canvas.drawRoundRect(new RectF(left, top, left + barWidth, top + height),
                        barWidth / 2f, barWidth / 2f, paint);
            }
            if (active && isAttachedToWindow() && getVisibility() == View.VISIBLE) {
                postInvalidateOnAnimation();
            }
        }
    }

    static final class GlyphDrawable extends Drawable {
        static final int SCAN = 0;
        static final int PASTE = 1;
        static final int PHONE = 2;
        static final int GEAR = 3;
        static final int MONITOR = 4;
        static final int BACK = 5;
        static final int FLASH = 6;
        static final int REFRESH = 7;
        static final int LOCK = 8;
        static final int TOUCH = 9;
        static final int AUDIO = 10;
        static final int WARNING = 11;
        static final int CLOSE = 12;
        static final int CHECK = 13;

        private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
        private final int kind;
        private final int size;
        private final float density;

        GlyphDrawable(Context context, int kind, int color) {
            this.kind = kind;
            density = context.getResources().getDisplayMetrics().density;
            size = Math.round(22 * density);
            paint.setColor(color);
            paint.setStyle(Paint.Style.STROKE);
            paint.setStrokeWidth(1.5f * density);
            paint.setStrokeCap(Paint.Cap.ROUND);
            paint.setStrokeJoin(Paint.Join.ROUND);
        }

        private Path path() {
            return new Path();
        }

        @Override
        public void draw(Canvas canvas) {
            float s = size;
            float d = density;
            float p = 4f * d;
            float cx = s / 2f;
            float cy = s / 2f;
            if (kind == SCAN) {
                float a = 5 * d;
                canvas.drawLine(p, p + a, p, p, paint);
                canvas.drawLine(p, p, p + a, p, paint);
                canvas.drawLine(s - p - a, p, s - p, p, paint);
                canvas.drawLine(s - p, p, s - p, p + a, paint);
                canvas.drawLine(s - p, s - p - a, s - p, s - p, paint);
                canvas.drawLine(s - p, s - p, s - p - a, s - p, paint);
                canvas.drawLine(p + a, s - p, p, s - p, paint);
                canvas.drawLine(p, s - p, p, s - p - a, paint);
                canvas.drawLine(p + 3 * d, cy, s - p - 3 * d, cy, paint);
            } else if (kind == PASTE) {
                RectF body = new RectF(p + 1 * d, p + 2 * d, s - p - 1 * d, s - p);
                canvas.drawRoundRect(body, 2.5f * d, 2.5f * d, paint);
                RectF clip = new RectF(cx - 3.5f * d, p, cx + 3.5f * d, p + 3.5f * d);
                canvas.drawRoundRect(clip, 1.5f * d, 1.5f * d, paint);
            } else if (kind == PHONE) {
                RectF body = new RectF(cx - 5f * d, p, cx + 5f * d, s - p);
                canvas.drawRoundRect(body, 3f * d, 3f * d, paint);
                canvas.drawLine(cx - 1.2f * d, s - p - 2.6f * d,
                        cx + 1.2f * d, s - p - 2.6f * d, paint);
            } else if (kind == GEAR) {
                canvas.drawCircle(cx, cy, 4.5f * d, paint);
                canvas.drawCircle(cx, cy, 1.4f * d, paint);
                for (int i = 0; i < 8; i++) {
                    double a = Math.PI * i / 4d;
                    canvas.drawLine(
                            cx + (float) Math.cos(a) * 6.1f * d,
                            cy + (float) Math.sin(a) * 6.1f * d,
                            cx + (float) Math.cos(a) * 7.6f * d,
                            cy + (float) Math.sin(a) * 7.6f * d, paint);
                }
            } else if (kind == MONITOR) {
                RectF screen = new RectF(p, p + 1 * d, s - p, s - p - 4.5f * d);
                canvas.drawRoundRect(screen, 2.4f * d, 2.4f * d, paint);
                canvas.drawLine(cx, s - p - 4.5f * d, cx, s - p - 1.5f * d, paint);
                canvas.drawLine(cx - 3.4f * d, s - p - 1.5f * d,
                        cx + 3.4f * d, s - p - 1.5f * d, paint);
            } else if (kind == BACK) {
                canvas.drawLine(s - 6.5f * d, cy, 6.5f * d, cy, paint);
                canvas.drawLine(6.5f * d, cy, 11.2f * d, cy - 4.7f * d, paint);
                canvas.drawLine(6.5f * d, cy, 11.2f * d, cy + 4.7f * d, paint);
            } else if (kind == FLASH) {
                Path bolt = path();
                bolt.moveTo(cx + 1.8f * d, p);
                bolt.lineTo(cx - 4.5f * d, cy + 1.2f * d);
                bolt.lineTo(cx - 0.2f * d, cy + 1.2f * d);
                bolt.lineTo(cx - 2.3f * d, s - p);
                bolt.lineTo(cx + 4.8f * d, cy - 1.6f * d);
                bolt.lineTo(cx + 0.6f * d, cy - 1.6f * d);
                bolt.close();
                canvas.drawPath(bolt, paint);
            } else if (kind == REFRESH) {
                RectF arc = new RectF(p + 1 * d, p + 1 * d, s - p - 1 * d, s - p - 1 * d);
                canvas.drawArc(arc, 42, 286, false, paint);
                canvas.drawLine(s - p - 5.4f * d, p + 2.8f * d,
                        s - p - 1.6f * d, p + 2.1f * d, paint);
                canvas.drawLine(s - p - 1.6f * d, p + 2.1f * d,
                        s - p - 2.1f * d, p + 6.2f * d, paint);
            } else if (kind == LOCK) {
                RectF body = new RectF(p + 2 * d, cy - 1 * d, s - p - 2 * d, s - p);
                canvas.drawRoundRect(body, 2.4f * d, 2.4f * d, paint);
                RectF shackle = new RectF(cx - 4 * d, p, cx + 4 * d, cy + 4 * d);
                canvas.drawArc(shackle, 180, 180, false, paint);
                canvas.drawLine(cx - 4 * d, cy + 2 * d, cx - 4 * d, cy - 0.5f * d, paint);
                canvas.drawLine(cx + 4 * d, cy + 2 * d, cx + 4 * d, cy - 0.5f * d, paint);
            } else if (kind == TOUCH) {
                canvas.drawCircle(cx, cy, 3.2f * d, paint);
                paint.setStyle(Paint.Style.FILL);
                canvas.drawCircle(cx, cy, 1.2f * d, paint);
                paint.setStyle(Paint.Style.STROKE);
                canvas.drawArc(new RectF(p, p, s - p, s - p), 205, 50, false, paint);
                canvas.drawArc(new RectF(p, p, s - p, s - p), 25, 50, false, paint);
                canvas.drawArc(new RectF(p, p, s - p, s - p), 115, 50, false, paint);
                canvas.drawArc(new RectF(p, p, s - p, s - p), 295, 50, false, paint);
            } else if (kind == AUDIO) {
                canvas.drawLine(cx - 4.5f * d, cy - 2.5f * d, cx - 4.5f * d, cy + 2.5f * d, paint);
                canvas.drawLine(cx, cy - 5f * d, cx, cy + 5f * d, paint);
                canvas.drawLine(cx + 4.5f * d, cy - 3.2f * d, cx + 4.5f * d, cy + 3.2f * d, paint);
            } else if (kind == WARNING) {
                Path tri = path();
                tri.moveTo(cx, p);
                tri.lineTo(s - p, s - p);
                tri.lineTo(p, s - p);
                tri.close();
                canvas.drawPath(tri, paint);
                canvas.drawLine(cx, cy - 2.5f * d, cx, cy + 1.5f * d, paint);
                paint.setStyle(Paint.Style.FILL);
                canvas.drawCircle(cx, cy + 4f * d, 0.9f * d, paint);
                paint.setStyle(Paint.Style.STROKE);
            } else if (kind == CLOSE) {
                canvas.drawLine(p + 3 * d, p + 3 * d, s - p - 3 * d, s - p - 3 * d, paint);
                canvas.drawLine(s - p - 3 * d, p + 3 * d, p + 3 * d, s - p - 3 * d, paint);
            } else if (kind == CHECK) {
                canvas.drawLine(p + 2 * d, cy, cx - 0.5f * d, s - p - 3 * d, paint);
                canvas.drawLine(cx - 0.5f * d, s - p - 3 * d, s - p - 1.5f * d, p + 4 * d, paint);
            } else {
                canvas.drawCircle(cx, cy, 5.2f * d, paint);
            }
        }

        @Override public void setAlpha(int alpha) { paint.setAlpha(alpha); }
        @Override public void setColorFilter(android.graphics.ColorFilter filter) { paint.setColorFilter(filter); }
        @Override public int getOpacity() { return android.graphics.PixelFormat.TRANSLUCENT; }
        @Override public int getIntrinsicWidth() { return size; }
        @Override public int getIntrinsicHeight() { return size; }
    }
}
