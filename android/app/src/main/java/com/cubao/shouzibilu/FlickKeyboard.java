// SPDX-License-Identifier: GPL-3.0-only
package com.cubao.shouzibilu;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.RectF;
import android.graphics.Typeface;
import android.util.SparseArray;
import android.view.HapticFeedbackConstants;
import android.view.MotionEvent;
import android.view.View;
import java.util.ArrayList;
import java.util.List;

final class FlickKeyboard extends View {
    interface Listener {
        void key(String key, boolean control, boolean command, boolean shift);
        boolean composing();
    }

    private static final int FIRST_REPEAT = 350, REPEAT_INTERVAL = 65;
    private static final int ACCENT = 0xff006d61, WHITE = 0xffffffff;
    private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final float density;
    private final Listener listener;
    private final View preview;
    private final Palette colors;
    private final List<Key> keys = new ArrayList<>();
    private final SparseArray<Press> active = new SparseArray<>();
    private final RectF area = new RectF();
    private final Path path = new Path();
    private Preferences prefs;
    private boolean shift, caps, ctrl, command, symbols, english, privateField;
    private String enter = "↵";
    private Press repeating, showing;

    private static final class Palette {
        final int board, white, ink, faint, side, shadow, arrow, arrowInk, escape, escapeInk;

        Palette(boolean dark) {
            board = dark ? 0xff1d292d : 0xffc6d1d1;
            white = dark ? 0xff37484d : WHITE;
            side = dark ? 0xff2b383e : 0xffe1e8e8;
            ink = dark ? 0xfff6fbfb : 0xff1b3438;
            faint = dark ? 0xffbfd0d1 : 0xff587379;
            shadow = dark ? 0xff121b1d : 0xff91a3a4;
            arrow = dark ? 0xff214c47 : 0xffcce6e0;
            arrowInk = dark ? 0xffa8ecda : 0xff075b50;
            escape = dark ? 0xff584337 : 0xffffead4;
            escapeInk = dark ? 0xffffd6b2 : 0xff914821;
        }
    }

    private static final class Key {
        final RectF rect;
        final String name;
        final int group;
        Key(float x, float y, float w, float h, String name, int group) {
            rect = new RectF(x, y, x + w, y + h);
            this.name = name;
            this.group = group;
        }
        boolean arrow() { return name.startsWith("Arrow"); }
        boolean repeats() { return arrow() || name.equals("Backspace"); }
    }

    private static final class Press {
        final Key key;
        final float x, y;
        int pick = -1;
        float dx, dy;
        boolean cancelled, hadPreedit;
        Press(Key key, float x, float y) {
            this.key = key;
            this.x = x;
            this.y = y;
        }
    }

    FlickKeyboard(Context context, boolean dark, Listener listener, View preview) {
        super(context);
        density = getResources().getDisplayMetrics().density;
        this.listener = listener;
        this.preview = preview;
        colors = new Palette(dark);
        setBackgroundColor(colors.board);
        setContentDescription("四向滑键");
        paint.setTextAlign(Paint.Align.CENTER);
    }

    void configure(Preferences prefs, boolean privateField) {
        cancel();
        this.prefs = prefs;
        this.privateField = privateField;
        shift = caps = ctrl = command = symbols = false;
        invalidate();
    }

    void setMode(boolean english, String enter) {
        this.english = english;
        this.enter = enter;
        invalidate();
    }

    @Override protected void onSizeChanged(int w, int h, int oldWidth, int oldHeight) {
        cancel();
        keys.clear();
        float row = (h - dp(8)) / 5, left = dp(3), top = dp(4);
        float col = (w - 2 * left) / 8;
        for (int i = 0; i < Flick.GROUPS.length; ++i) {
            keys.add(new Key(left + (1 + i % 6) * col, top + i / 6 * row * 2,
                    col, 2 * row, "", i));
        }
        String[] sides = {"Escape", "Tab", "Caps", "Shift", "Backspace", "\\", "Enter", "Shift"};
        for (int i = 0; i < sides.length; i++)
            keys.add(new Key(left + (i < 4 ? 0 : col * 7), top + (i % 4) * row, col, row, sides[i], -1));
        keys.add(new Key(left + col * 6, top + row * 2, col, row, "'", -1));
        keys.add(new Key(left + col * 6, top + row * 3, col, row, "ArrowUp", -1));
        String[] bottom = {"Ctrl", "Opt", "Cmd", " ", "Language", "ArrowLeft", "ArrowDown", "ArrowRight"};
        float[] widths = {.92f, .85f, .85f, 1.5f, .88f, 1, 1, 1};
        float x = left;
        for (int i = 0; i < bottom.length; ++i) {
            keys.add(new Key(x, top + 4 * row, widths[i] * col, row, bottom[i], -1));
            x += widths[i] * col;
        }
    }

    private float dp(float n) { return n * density; }

    private Key hit(float x, float y) {
        for (Key key : keys) if (key.rect.contains(x, y)) return key;
        return null;
    }

    private void feedback() {
        if (prefs.haptic) performHapticFeedback(HapticFeedbackConstants.KEYBOARD_TAP);
    }

    private void send(String key) {
        boolean wasShift = shift, wasCtrl = ctrl, wasCommand = command;
        shift = ctrl = command = symbols = false;
        listener.key(key, wasCtrl, wasCommand, wasShift);
    }

    private void press(Press p) {
        String name = p.key.name;
        if (p.key.group >= 0) {
            if (p.pick >= 0) send(character(p.key.group, p.pick));
            return;
        }
        switch (name) {
            case "Caps": caps = !caps; break;
            case "Shift": shift = !shift; break;
            case "Ctrl": ctrl = !ctrl; command = false; break;
            case "Cmd": command = !command; ctrl = false; break;
            case "Opt": symbols = !symbols; break;
            default: send(translate(name)); break;
        }
    }

    private String translate(String name) {
        if (shift && name.equals("'")) return "\"";
        if (shift && name.equals("\\")) return "|";
        return name;
    }

    private String character(int group, int corner) {
        return String.valueOf(Flick.character(group, corner, caps, shift, symbols));
    }

    private final Runnable repeat = new Runnable() {
        @Override public void run() {
            Press p = repeating;
            if (p == null || p.cancelled || !isShown()) return;
            // A held backspace that started in the preedit must never delete
            // previously committed text when the last raw letter disappears.
            if (p.hadPreedit && !listener.composing()) return;
            listener.key(p.key.name, false, false, false);
            if (repeating == p) postDelayed(this, REPEAT_INTERVAL);
        }
    };

    private void stopRepeat() {
        repeating = null;
        removeCallbacks(repeat);
    }

    private void begin(int id, float x, float y) {
        Key key = hit(x, y);
        if (key == null || prefs == null) return;
        stopRepeat();
        Press p = new Press(key, x, y);
        active.put(id, p);
        if (key.group >= 0) {
            showing = p;
        } else {
            feedback();
            if (key.repeats()) {
                p.hadPreedit = listener.composing();
                if (!ctrl && !command && !shift) {
                    repeating = p;
                    postDelayed(repeat, FIRST_REPEAT);
                }
                press(p);
            }
        }
    }

    private void move(Press p, float x, float y) {
        if (p == null || p.cancelled) return;
        if (p.key.group < 0) {
            if (!p.key.rect.contains(x, y)) {
                p.cancelled = true;
                if (p == repeating) stopRepeat();
            }
            return;
        }
        p.dx = (x - p.x) / density;
        p.dy = (y - p.y) / density;
        int next = Flick.pick(p.pick, p.dx, p.dy, prefs.distance);
        if (next >= 0 && next != p.pick) feedback();
        p.pick = next;
    }

    private void end(int id, float x, float y) {
        Press p = active.get(id);
        if (p == null) return;
        active.remove(id);
        move(p, x, y);
        if (p == repeating) stopRepeat();
        if (p == showing) {
            showing = null;
            for (int i = 0; i < active.size(); ++i) {
                Press other = active.valueAt(i);
                if (other.key.group >= 0) showing = other;
            }
        }
        if (!p.cancelled && !p.key.repeats()) press(p);
    }

    @Override public boolean onTouchEvent(MotionEvent e) {
        int index = e.getActionIndex();
        switch (e.getActionMasked()) {
            case MotionEvent.ACTION_DOWN:
                cancel();
                // fall through
            case MotionEvent.ACTION_POINTER_DOWN:
                begin(e.getPointerId(index), e.getX(index), e.getY(index));
                break;
            case MotionEvent.ACTION_MOVE:
                for (int i = 0; i < e.getPointerCount(); i++)
                    move(active.get(e.getPointerId(i)), e.getX(i), e.getY(i));
                break;
            case MotionEvent.ACTION_POINTER_UP:
            case MotionEvent.ACTION_UP:
                if ((e.getFlags() & MotionEvent.FLAG_CANCELED) != 0) cancel();
                else end(e.getPointerId(index), e.getX(index), e.getY(index));
                break;
            case MotionEvent.ACTION_CANCEL:
                cancel();
                break;
            default: return false;
        }
        invalidate();
        preview.invalidate();
        return true;
    }

    void cancel() {
        stopRepeat();
        active.clear();
        showing = null;
        invalidate();
        preview.invalidate();
    }

    @Override protected void onDetachedFromWindow() {
        cancel();
        super.onDetachedFromWindow();
    }

    private boolean armed(String name) {
        switch (name) {
            case "Shift": return shift;
            case "Caps": return caps;
            case "Ctrl": return ctrl;
            case "Cmd": return command;
            case "Opt": return symbols;
            default: return false;
        }
    }

    private String label(String name) {
        switch (name) {
            case "Language": return english ? "EN" : "中";
            case "Escape": return "Esc";
            case "Shift": return "⇧";
            case "Backspace": return "⌫";
            case "Enter": return enter;
            case "Opt": return symbols ? "ABC" : "符";
            case "Cmd": return paint.hasGlyph("⌘") ? "⌘" : "Cmd";
            case " ": return english ? "space" : "空格";
            default: return translate(name);
        }
    }

    @Override protected void onDraw(Canvas canvas) {
        float pad = Math.min(dp(2), getWidth() * .005f);
        for (Key key : keys) {
            Press touch = null;
            for (int i = 0; i < active.size(); ++i) {
                Press p = active.valueAt(i);
                if (p.key == key && !p.cancelled) touch = p;
            }
            String name = key.name;
            boolean group = key.group >= 0;
            boolean pressed = touch != null || armed(name);
            area.set(key.rect);
            area.inset(pad, pad);
            int bg = key.arrow() ? colors.arrow : name.equals("Escape") ? colors.escape :
                    group || name.equals(" ") ? colors.white : colors.side;
            area.offset(0, dp(1.4f));
            box(canvas, area, colors.shadow, 7);
            area.offset(0, -dp(1.4f));
            box(canvas, area, pressed ? ACCENT : bg, 7);
            if (group) {
                if (pressed) {
                    area.inset(dp(1.6f), dp(1.6f));
                    box(canvas, area, bg, 6);
                }
                drawGroup(canvas, key.group, area, privateField ? null : touch, false, false);
            } else {
                int color = pressed ? WHITE : key.arrow() ? colors.arrowInk :
                        name.equals("Escape") ? colors.escapeInk : colors.ink;
                if (key.arrow() || name.equals("Shift") || (name.equals("Enter") && enter.equals("↵")))
                    arrow(canvas, name, area.centerX(), area.centerY(), color);
                else {
                    String txt = label(name);
                    text(canvas, txt, area.centerX(), area.centerY(), area.width() - dp(3),
                            txt.length() == 1 ? 21 : txt.length() == 2 ? 14 : 13, color, false);
                }
            }
        }
    }

    private void arrow(Canvas canvas, String name, float x, float y, int color) {
        canvas.save();
        canvas.translate(x, y);
        canvas.rotate(name.equals("ArrowRight") ? 90 : name.equals("ArrowDown") ? 180 :
                name.equals("ArrowLeft") ? 270 : 0);
        path.rewind();
        if (name.equals("Shift")) {
            path.moveTo(0, -dp(8));
            path.lineTo(dp(9), dp(1)); path.lineTo(dp(4), dp(1));
            path.lineTo(dp(4), dp(7)); path.lineTo(-dp(4), dp(7));
            path.lineTo(-dp(4), dp(1)); path.lineTo(-dp(9), dp(1));
            path.close();
        } else if (name.equals("Enter")) {
            path.moveTo(dp(8), -dp(6)); path.lineTo(dp(8), dp(1)); path.lineTo(-dp(8), dp(1));
            path.moveTo(-dp(3), -dp(4)); path.lineTo(-dp(8), dp(1)); path.lineTo(-dp(3), dp(6));
        } else {
            path.moveTo(0, dp(8)); path.lineTo(0, -dp(8));
            path.moveTo(-dp(6), -dp(2)); path.lineTo(0, -dp(8)); path.lineTo(dp(6), -dp(2));
        }
        paint.setColor(color);
        paint.setStyle(Paint.Style.STROKE);
        paint.setStrokeCap(Paint.Cap.ROUND);
        paint.setStrokeJoin(Paint.Join.ROUND);
        paint.setStrokeWidth(dp(2));
        canvas.drawPath(path, paint);
        paint.setStyle(Paint.Style.FILL);
        canvas.restore();
    }

    private void text(Canvas canvas, String txt, float x, float y, float max, float size,
                      int color, boolean bold) {
        paint.setColor(color);
        paint.setTypeface(bold ? Typeface.DEFAULT_BOLD : Typeface.DEFAULT);
        paint.setTextSize(dp(size));
        float width = paint.measureText(txt);
        if (width > max) paint.setTextSize(dp(size) * max / width);
        canvas.drawText(txt, x, y - (paint.ascent() + paint.descent()) * .5f, paint);
    }

    private void box(Canvas canvas, RectF r, int color, float radius) {
        paint.setColor(color);
        canvas.drawRoundRect(r, dp(radius), dp(radius), paint);
    }

    private final RectF tile = new RectF();

    private void drawGroup(Canvas canvas, int group, RectF rect, Press touch, boolean large, boolean near) {
        float w = rect.width() / 2, h = rect.height() / 2;
        for (int i = 0; i < 4; ++i) {
            float x = rect.left + (i % 2 + .5f) * w, y = rect.top + (i / 2 + .5f) * h;
            boolean picked = touch != null && touch.pick == i;
            if (picked || large) {
                tile.set(x - w / 2, y - h / 2, x + w / 2, y + h / 2);
                tile.inset(dp(large ? 1.5f : .7f), dp(1));
                box(canvas, tile, picked ? ACCENT : colors.side, large ? 9 : 5);
            }
            String raw = character(group, i);
            boolean number = !symbols && group < 5 && i < 2;
            String face = symbols ? raw : raw.toUpperCase(java.util.Locale.ROOT);
            String hint = null;
            if (large && !near && !symbols && !shift) {
                if (number) hint = "数字";
                else if (!english && !caps) hint = prefs.hints.get(raw);
            }
            boolean showHint = hint != null && !hint.isEmpty() && h >= dp(39);
            int color = picked ? WHITE : number || near ? colors.faint : colors.ink;
            float size = large && !near ? (h < dp(42) ? 20 : 26) : number ? 14 : 17;
            text(canvas, face, x, y - (showHint ? dp(7) : 0), w - dp(1), size, color, true);
            if (showHint) text(canvas, hint, x, y + dp(13), w - dp(7), 12, color, false);
        }
        paint.setColor(colors.shadow);
        canvas.drawCircle(rect.centerX(), rect.centerY(), dp(large ? 3 : 2), paint);
        if (large && touch != null) {
            double scale = Math.min(1, 16 / Math.max(1, Math.hypot(touch.dx, touch.dy)));
            float x = rect.centerX() + dp((float)(touch.dx * scale));
            float y = rect.centerY() + dp((float)(touch.dy * scale));
            paint.setColor(WHITE);
            canvas.drawCircle(x, y, dp(5), paint);
            paint.setColor(0xffec9837);
            canvas.drawCircle(x, y, dp(3.5f), paint);
        }
    }

    // Coordinates in the IME's transparent overlay, never a system overlay window.
    void drawPreview(Canvas canvas, float boardTop) {
        if (showing == null || privateField) return;
        Key key = showing.key;
        float edge = dp(5), w = Math.min(dp(142), getWidth() * .44f);
        float h = Math.min(dp(125), boardTop - edge * 2);
        boolean neighbors = prefs.lens == 2;
        float x = (getWidth() - w) / 2;
        if (prefs.lens == 0) {
            x = key.rect.centerX() < getWidth() / 2f
                    ? key.rect.right + dp(6) : key.rect.left - w - dp(6);
        }
        x = Math.max(edge, Math.min(getWidth() - edge - w, x));
        float bottom = prefs.lens == 0 ? boardTop + key.rect.top - dp(14) : boardTop - edge;
        bottom = Math.max(h + edge, bottom);
        float extra = neighbors ? Math.min(dp(92), x - edge) : 0;
        area.set(x - extra, bottom - h, x + w + extra, bottom);
        area.offset(0, dp(2));
        box(canvas, area, 0x45000000, 14);
        area.offset(0, -dp(2));
        box(canvas, area, colors.white, 14);
        int group = key.group;
        if (neighbors) {
            int last = group < 6 ? 5 : 10;
            if (group % 6 != 0) {
                area.set(x - extra + edge, bottom - .85f * h, x, bottom - .15f * h);
                drawGroup(canvas, group - 1, area, null, true, true);
            }
            if (group < last) {
                area.set(x + w, bottom - .85f * h, x + w + extra - edge, bottom - .15f * h);
                drawGroup(canvas, group + 1, area, null, true, true);
            }
        }
        area.set(x + edge, bottom - h + edge, x + w - edge, bottom - edge);
        drawGroup(canvas, group, area, showing, true, false);
    }
}
