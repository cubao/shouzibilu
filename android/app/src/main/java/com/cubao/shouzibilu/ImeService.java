// SPDX-License-Identifier: GPL-3.0-only
package com.cubao.shouzibilu;

import android.content.Intent;
import android.content.SharedPreferences;
import android.content.res.AssetManager;
import android.content.res.Configuration;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.drawable.ColorDrawable;
import android.inputmethodservice.InputMethodService;
import android.os.Build;
import android.os.Handler;
import android.os.Looper;
import android.os.SystemClock;
import android.text.InputType;
import android.view.InputDevice;
import android.view.KeyCharacterMap;
import android.view.KeyEvent;
import android.view.View;
import android.view.Window;
import android.view.WindowInsets;
import android.view.inputmethod.EditorInfo;
import android.view.inputmethod.InputConnection;
import android.view.inputmethod.InputMethodManager;
import android.widget.FrameLayout;
import java.util.ArrayDeque;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;

public final class ImeService extends InputMethodService
        implements FlickKeyboard.Listener, CandidateBar.Listener,
        SharedPreferences.OnSharedPreferenceChangeListener {
    private final Handler main = new Handler(Looper.getMainLooper());
    private final ExecutorService loader = Executors.newSingleThreadExecutor();
    private final ArrayDeque<String> pending = new ArrayDeque<>();
    private NativeIme engine;
    private NativeIme.Result result;
    private Preferences prefs;
    private String loading;
    private int request;
    private boolean english, preferEnglish, password;
    private CandidateBar bar;
    private FlickKeyboard keyboard;
    private String enter = "↵";
    private int enterAction;
    private int expectedCursor = -1, selection = -1;

    @Override public void onCreate() {
        super.onCreate();
        configure();
        Preferences.storage(this).registerOnSharedPreferenceChangeListener(this);
    }

    @Override public void onSharedPreferenceChanged(SharedPreferences storage, String name) {
        // Hiding and reopening the keyboard on the same field does not
        // necessarily start a new input connection. Refresh the live view too.
        configure();
        if (keyboard != null) keyboard.configure(prefs, password);
        clear();
    }

    private void configure() {
        prefs = new Preferences(this);
        if (engine != null && !prefs.scheme.equals(engine.scheme)) {
            engine.close();
            engine = null;
        }
        if (engine == null && !prefs.scheme.equals(loading)) {
            final int token = ++request;
            final String scheme = loading = prefs.scheme;
            final AssetManager assets = getApplicationContext().getAssets();
            loader.execute(() -> {
                NativeIme created;
                try {
                    created = new NativeIme(assets, scheme);
                } catch (RuntimeException | LinkageError failure) {
                    created = null;
                }
                final NativeIme value = created;
                main.post(() -> ready(token, value));
            });
        }
    }

    private void ready(int token, NativeIme value) {
        if (token != request) {
            if (value != null) value.close();
            return;
        }
        loading = null;
        engine = value;
        if (engine != null) engine.reset(prefs.punctuation);
        while (!pending.isEmpty()) key(pending.removeFirst(), false, false, false);
        render();
    }

    @Override public void onDestroy() {
        Preferences.storage(this).unregisterOnSharedPreferenceChangeListener(this);
        ++request;
        loader.shutdownNow();
        clear();
        if (engine != null) engine.close();
        engine = null;
        super.onDestroy();
    }

    @Override public boolean onEvaluateFullscreenMode() { return false; }

    @Override public View onCreateInputView() {
        if (keyboard != null) keyboard.cancel();
        Window window = getWindow().getWindow();
        if (window != null) window.setBackgroundDrawable(new ColorDrawable(Color.TRANSPARENT));

        Configuration config = getResources().getConfiguration();
        boolean dark = (config.uiMode & Configuration.UI_MODE_NIGHT_MASK) == Configuration.UI_MODE_NIGHT_YES;
        boolean compact = config.screenHeightDp < 480;
        int previewSpace = dp(compact ? 54 : 90);
        int strip = dp(compact ? 53 : 64);
        int board = dp(compact ? 173 : Math.max(211, Math.min(258, config.screenHeightDp / 3)));
        int boardTop = previewSpace + strip;
        FrameLayout root = new FrameLayout(this);
        View overlay = new View(this) {
            @Override protected void onDraw(Canvas canvas) { keyboard.drawPreview(canvas, boardTop); }
        };
        bar = new CandidateBar(this, dark, this);
        keyboard = new FlickKeyboard(this, dark, this, overlay);
        keyboard.configure(prefs, password);
        addLayer(root, bar, previewSpace, strip);
        addLayer(root, keyboard, boardTop, board);
        addLayer(root, overlay, 0, boardTop + board);
        // On edge-to-edge windows the IME extends behind system navigation.
        // Keep the full key area above the actual three-button or gesture bar.
        View navigation = new View(this);
        navigation.setBackgroundColor(0xff1d292d);
        addLayer(root, navigation, boardTop + board, 0);
        root.setOnApplyWindowInsetsListener((v, insets) -> {
            int bottom = Build.VERSION.SDK_INT >= 30
                    ? insets.getInsets(WindowInsets.Type.navigationBars()).bottom
                    : insets.getSystemWindowInsetBottom();
            // In gesture mode Android draws its hide/switch IME controls in
            // a 48 dp strip, above the reported height of the gesture handle.
            if (bottom > 0) bottom = Math.max(dp(48), bottom);
            if (navigation.getLayoutParams().height != bottom) {
                navigation.getLayoutParams().height = bottom;
                navigation.requestLayout();
            }
            return insets;
        });
        render();
        return root;
    }

    private static void addLayer(FrameLayout root, View v, int top, int height) {
        FrameLayout.LayoutParams params = new FrameLayout.LayoutParams(-1, height);
        params.topMargin = top;
        root.addView(v, params);
    }

    private int dp(int value) {
        return Math.round(value * getResources().getDisplayMetrics().density);
    }

    @Override public void onComputeInsets(Insets out) {
        super.onComputeInsets(out);
        if (bar == null || !bar.isShown()) return;
        // Give the transparent space reserved for the loupe back to the host.
        int[] location = new int[2];
        bar.getLocationInWindow(location);
        out.contentTopInsets = out.visibleTopInsets = location[1];
        out.touchableInsets = Insets.TOUCHABLE_INSETS_CONTENT;
    }

    @Override public void onStartInput(EditorInfo info, boolean restarting) {
        super.onStartInput(info, restarting);
        if (engine == null && loading == null) configure();
        int type = info.inputType & InputType.TYPE_MASK_CLASS;
        int variation = info.inputType & InputType.TYPE_MASK_VARIATION;
        password = (type == InputType.TYPE_CLASS_NUMBER && variation == InputType.TYPE_NUMBER_VARIATION_PASSWORD)
                || (type == InputType.TYPE_CLASS_TEXT && (variation == InputType.TYPE_TEXT_VARIATION_PASSWORD
                || variation == InputType.TYPE_TEXT_VARIATION_VISIBLE_PASSWORD
                || variation == InputType.TYPE_TEXT_VARIATION_WEB_PASSWORD));
        boolean address = type == InputType.TYPE_CLASS_TEXT && (variation == InputType.TYPE_TEXT_VARIATION_URI
                || variation == InputType.TYPE_TEXT_VARIATION_EMAIL_ADDRESS
                || variation == InputType.TYPE_TEXT_VARIATION_WEB_EMAIL_ADDRESS);
        english = preferEnglish || password || address || type == InputType.TYPE_CLASS_NUMBER
                || type == InputType.TYPE_CLASS_PHONE || type == InputType.TYPE_CLASS_DATETIME;
        enterAction = (info.imeOptions & EditorInfo.IME_FLAG_NO_ENTER_ACTION) != 0
                ? EditorInfo.IME_ACTION_NONE : info.imeOptions & EditorInfo.IME_MASK_ACTION;
        enter = actionLabel(enterAction);
        if (info.actionLabel != null && info.actionId != 0
                && (info.imeOptions & EditorInfo.IME_FLAG_NO_ENTER_ACTION) == 0) {
            enterAction = info.actionId;
            enter = info.actionLabel.toString();
        }
        clear();
        selection = Math.min(info.initialSelStart, info.initialSelEnd);
        if (keyboard != null) keyboard.configure(prefs, password);
        render();
    }

    @Override public void onStartInputView(EditorInfo info, boolean restarting) {
        super.onStartInputView(info, restarting);
        if (keyboard != null) keyboard.configure(prefs, password);
        render();
    }

    private static String actionLabel(int action) {
        switch (action) {
            case EditorInfo.IME_ACTION_DONE: return "完成";
            case EditorInfo.IME_ACTION_SEARCH: return "搜索";
            case EditorInfo.IME_ACTION_SEND: return "发送";
            case EditorInfo.IME_ACTION_NEXT: return "下项";
            case EditorInfo.IME_ACTION_GO: return "前往";
            case EditorInfo.IME_ACTION_PREVIOUS: return "上项";
            default: return "↵";
        }
    }

    @Override public void onUpdateSelection(int oldStart, int oldEnd, int start, int end,
                                             int candidatesStart, int candidatesEnd) {
        super.onUpdateSelection(oldStart, oldEnd, start, end, candidatesStart, candidatesEnd);
        boolean ownChange = start == end && start == expectedCursor;
        selection = Math.min(start, end);
        expectedCursor = -1;
        if (!ownChange && (start != oldStart || end != oldEnd) && (composing() || !pending.isEmpty())) {
            clear();
        }
    }

    @Override public void onFinishInputView(boolean finishingInput) {
        clear();
        super.onFinishInputView(finishingInput);
    }

    @Override public void onFinishInput() {
        clear();
        super.onFinishInput();
    }

    private void clear() {
        if (keyboard != null) keyboard.cancel();
        if (engine != null) engine.reset(prefs.punctuation);
        pending.clear();
        expectedCursor = -1;
        result = null;
        render();
    }

    private void render() {
        if (keyboard == null) return;
        boolean latin = english || (engine == null && loading == null);
        keyboard.setMode(latin, composing() ? "原文" : enter);
        String title = prefs.schemes.get(prefs.scheme);
        if (password) title = "密码 · 英文";
        else if (loading != null) title = "载入词典…";
        else if (engine == null) title = "词典不可用 · 英文";
        else if (english) title = "英文";
        else if (!engine.hasModel) title += " · 词频";
        bar.show(result, title);
    }

    @Override public boolean composing() { return result != null && !result.preedit.isEmpty(); }

    private void commit(InputConnection connection, String text) {
        if (selection >= 0) {
            selection += text.length();
            expectedCursor = selection;
        }
        if (!connection.commitText(text, 1)) clear();
    }

    private void chinese(InputConnection connection, String key) {
        try {
            result = engine.press(key);
            if (!result.commit.isEmpty()) commit(connection, result.commit);
        } catch (IllegalStateException e) {
            clear();
        }
        render();
    }

    @Override public void key(String key, boolean ctrl, boolean cmd, boolean shift) {
        InputConnection connection = getCurrentInputConnection();
        if (connection == null || !getCurrentInputStarted()) return;
        if (key.equals("Language") || (cmd && key.equals(" "))) {
            if (password) return;
            if (composing()) chinese(connection, "Enter");
            pending.clear();
            preferEnglish = english = !english;
            render();
            return;
        }
        if (ctrl || cmd) {
            if (composing()) chinese(connection, "Escape");
            shortcut(connection, key, cmd, shift);
            return;
        }
        if (!english && loading != null) {
            // Bind startup keystrokes to this field only. clear() drops them
            // on focus loss and ready() never uses an old engine generation.
            if (pending.size() < 128) pending.addLast(key);
            return;
        }
        if (composing()) {
            if (key.equals("ArrowUp")) key = "PageUp";
            if (key.equals("ArrowDown")) key = "PageDown";
            if (key.equals("Tab")) key = " ";
            chinese(connection, key);
            return;
        }
        // Unspecified actions (common in terminals) still need a real Return.
        if (key.equals("Enter") && !enter.equals("↵") && connection.performEditorAction(enterAction)) return;
        int code = code(key);
        if (code != KeyEvent.KEYCODE_UNKNOWN) {
            send(connection, code, shift ? KeyEvent.META_SHIFT_ON : 0);
        } else if (key.length() == 1) {
            if (english || engine == null) commit(connection, key);
            else chinese(connection, key);
        }
    }

    private static int code(String key) {
        switch (key) {
            case "Escape": return KeyEvent.KEYCODE_ESCAPE;
            case "Tab": return KeyEvent.KEYCODE_TAB;
            case "Enter": return KeyEvent.KEYCODE_ENTER;
            case "Backspace": return KeyEvent.KEYCODE_DEL;
            case "ArrowUp": return KeyEvent.KEYCODE_DPAD_UP;
            case "ArrowDown": return KeyEvent.KEYCODE_DPAD_DOWN;
            case "ArrowLeft": return KeyEvent.KEYCODE_DPAD_LEFT;
            case "ArrowRight": return KeyEvent.KEYCODE_DPAD_RIGHT;
            default: return KeyEvent.KEYCODE_UNKNOWN;
        }
    }

    private void shortcut(InputConnection connection, String key, boolean cmd, boolean shift) {
        if (cmd) {
            switch (key) {
                case "ArrowLeft": send(connection, KeyEvent.KEYCODE_MOVE_HOME, 0); return;
                case "ArrowRight": send(connection, KeyEvent.KEYCODE_MOVE_END, 0); return;
                case "a": connection.performContextMenuAction(android.R.id.selectAll); return;
                case "c": connection.performContextMenuAction(android.R.id.copy); return;
                case "x": connection.performContextMenuAction(android.R.id.cut); return;
                case "v": connection.performContextMenuAction(android.R.id.paste); return;
            }
        }
        int keyCode = code(key);
        int meta = KeyEvent.META_CTRL_ON | (shift ? KeyEvent.META_SHIFT_ON : 0);
        if (key.length() == 1) {
            KeyEvent[] strokes = KeyCharacterMap.load(KeyCharacterMap.VIRTUAL_KEYBOARD).getEvents(key.toCharArray());
            if (strokes == null) return;
            for (KeyEvent event : strokes) {
                if (event.getAction() == KeyEvent.ACTION_DOWN && !KeyEvent.isModifierKey(event.getKeyCode())) {
                    keyCode = event.getKeyCode();
                    meta |= event.getMetaState();
                    break;
                }
            }
        }
        if (keyCode != KeyEvent.KEYCODE_UNKNOWN) send(connection, keyCode, meta);
    }

    private static void send(InputConnection input, int code, int meta) {
        long now = SystemClock.uptimeMillis();
        KeyEvent down = new KeyEvent(now, now, KeyEvent.ACTION_DOWN, code, 0, meta,
                KeyCharacterMap.VIRTUAL_KEYBOARD, 0, KeyEvent.FLAG_SOFT_KEYBOARD, InputDevice.SOURCE_KEYBOARD);
        input.sendKeyEvent(down);
        input.sendKeyEvent(KeyEvent.changeAction(down, KeyEvent.ACTION_UP));
    }

    @Override public void page(boolean forward) {
        if (composing()) key(forward ? "PageDown" : "PageUp", false, false, false);
    }

    @Override public void select(NativeIme.Result state, int index) {
        if (state == result && index >= 0 && index < state.candidates.length)
            key(String.valueOf(index + 1), false, false, false);
    }

    @Override public void pickKeyboard() {
        getSystemService(InputMethodManager.class).showInputMethodPicker();
    }

    @Override public void settings() {
        startActivity(new Intent(this, SettingsActivity.class).addFlags(
                Intent.FLAG_ACTIVITY_NEW_TASK | Intent.FLAG_ACTIVITY_CLEAR_TOP));
    }

    @Override public void hide() { requestHideSelf(0); }
}
