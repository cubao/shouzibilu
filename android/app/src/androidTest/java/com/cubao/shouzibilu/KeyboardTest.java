// SPDX-License-Identifier: GPL-3.0-only
package com.cubao.shouzibilu;

import android.content.Context;
import android.test.InstrumentationTestCase;
import android.view.MotionEvent;
import android.view.View;
import java.util.ArrayList;
import java.util.List;

// Platform-only instrumented tests. No test libraries in the shipping IME.
@SuppressWarnings("deprecation")
public final class KeyboardTest extends InstrumentationTestCase {
    private Context context() { return getInstrumentation().getTargetContext(); }

    private NativeIme.Result type(NativeIme ime, String text) {
        NativeIme.Result last = null;
        for (int i = 0; i < text.length(); ++i) last = ime.press(text.substring(i, i + 1));
        return last;
    }

    public void testBundledDictionaryAndModel() {
        assertEquals(10, new Preferences(context()).schemes.size());
        try (NativeIme ime = new NativeIme(context().getAssets(), "ziranma")) {
            assertTrue(ime.hasModel);
            NativeIme.Result state = type(ime, "ubji");
            assertEquals("ub ji", state.preedit);
            assertEquals("手机", state.candidates[0]);
            assertEquals("", state.commit);
            assertEquals("手机", ime.press(" ").commit);
            assertEquals("，", ime.press(",").commit);
            assertEquals("你好", type(ime, "nihk1").commit);
            assertEquals("。", ime.press(".").commit);
            ime.reset("en");
            assertEquals(".", ime.press(".").commit);
            assertEquals("ubji", type(ime, "ubji").preedit.replace(" ", ""));
            assertEquals("ubji", ime.press("Enter").commit);
        }
    }

    public void testFullPinyinAndPartialSelection() {
        try (NativeIme ime = new NativeIme(context().getAssets(), "full")) {
            assertEquals("你好", type(ime, "nihao").candidates[0]);
            assertTrue(ime.press("ArrowLeft").preedit.contains("|"));
            NativeIme.Result part = ime.press(" ");
            assertEquals("你", part.commit);
            assertEquals("hao", part.preedit);
            assertEquals("好", ime.press(" ").commit);
            NativeIme.Result page = type(ime, "shi");
            assertTrue(page.pages > 1);
            assertEquals(2, ime.press("PageDown").page);
            assertEquals(1, ime.press("PageUp").page);
            assertEquals("", ime.press("Escape").preedit);
            type(ime, "xi'an");
            assertEquals("西安", ime.press(" ").commit);
            type(ime, "zhong");
            ime.reset("zh");
            assertEquals(" ", ime.press(" ").commit);
        }
    }

    public void testDirectionsAndModifiers() {
        assertEquals(-1, Flick.pick(-1, 8, 8, 13));
        assertEquals(-1, Flick.pick(-1, 31, 1, 13));
        assertEquals(0, Flick.pick(-1, -15, -20, 13));
        assertEquals(1, Flick.pick(0, 10, -15, 13));
        assertEquals(1, Flick.pick(1, -1, -15, 13));
        assertEquals(2, Flick.pick(1, -20, 10, 13));
        assertEquals(3, Flick.pick(2, 20, 10, 13));
        assertEquals(-1, Flick.pick(3, 4, 4, 13));
        assertEquals('u', Flick.character(3, 2, false, false, false));
        assertEquals('U', Flick.character(3, 2, true, false, false));
        assertEquals('u', Flick.character(3, 2, true, true, false));
        assertEquals('{', Flick.character(5, 2, false, true, false));
        assertEquals(';', Flick.character(10, 1, false, false, false));
        for (int i = 0; i < Flick.GROUPS.length; ++i) {
            assertEquals(4, Flick.SYMBOLS[i].length());
            for (int j = 0; j < 4; ++j) assertTrue(Flick.character(i, j, false, true, false) > 0);
        }
    }

    private static void touch(View view, int action, int x, int y) {
        MotionEvent event = MotionEvent.obtain(0, 0, action, x, y, 0);
        view.dispatchTouchEvent(event);
        event.recycle();
    }

    public void testRealViewLocksGroupAndCancels() throws Throwable {
        runTestOnUiThread(() -> {
            List<String> sent = new ArrayList<>();
            FlickKeyboard keyboard = new FlickKeyboard(context(), false, new FlickKeyboard.Listener() {
                public void key(String key, boolean ctrl, boolean cmd, boolean shift) { sent.add(key); }
                public boolean composing() { return false; }
            }, new View(context()));
            keyboard.configure(new Preferences(context()), false);
            keyboard.layout(0, 1080, 1080, 1740);
            // Start in 78/UI, cross into the neighboring group, return to origin.
            touch(keyboard, MotionEvent.ACTION_DOWN, 615, 110);
            touch(keyboard, MotionEvent.ACTION_MOVE, 490, 220);
            touch(keyboard, MotionEvent.ACTION_UP, 615, 110);
            assertTrue(sent.isEmpty());
            touch(keyboard, MotionEvent.ACTION_DOWN, 615, 110);
            touch(keyboard, MotionEvent.ACTION_MOVE, 490, 220);
            touch(keyboard, MotionEvent.ACTION_CANCEL, 490, 220);
            assertTrue(sent.isEmpty());
            touch(keyboard, MotionEvent.ACTION_DOWN, 615, 110);
            touch(keyboard, MotionEvent.ACTION_UP, 490, 220);
            assertEquals("u", sent.get(0));
            // Pressing an arrow sends immediately. Sliding away never sends another.
            touch(keyboard, MotionEvent.ACTION_DOWN, 876, 455);
            assertEquals("ArrowUp", sent.get(1));
            touch(keyboard, MotionEvent.ACTION_MOVE, 876, 575);
            touch(keyboard, MotionEvent.ACTION_UP, 876, 575);
            assertEquals(2, sent.size());
        });
    }
}
