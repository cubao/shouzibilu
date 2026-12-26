// SPDX-License-Identifier: GPL-3.0-only
package com.cubao.shouzibilu;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.ComponentName;
import android.content.Intent;
import android.graphics.Insets;
import android.graphics.Rect;
import android.graphics.Typeface;
import android.graphics.drawable.GradientDrawable;
import android.os.Build;
import android.os.Bundle;
import android.provider.Settings;
import android.text.InputType;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
import android.view.WindowInsets;
import android.view.inputmethod.InputMethodInfo;
import android.view.inputmethod.InputMethodManager;
import android.widget.EditText;
import android.widget.FrameLayout;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;
import android.widget.Toast;
import java.io.BufferedReader;
import java.io.IOException;
import java.io.InputStreamReader;
import java.nio.charset.StandardCharsets;
import java.util.Arrays;

public final class SettingsActivity extends Activity {
    private static final int INK = 0xff1b3438, MUTED = 0xff516864, GREEN = 0xff006d61;
    private static final int FILL = ViewGroup.LayoutParams.MATCH_PARENT;
    private static final int WRAP = ViewGroup.LayoutParams.WRAP_CONTENT;
    private InputMethodManager methods;
    private Preferences prefs;
    private LinearLayout content, section;
    private TextView status, enable, choose;

    @Override protected void onCreate(Bundle state) {
        super.onCreate(state);
        methods = getSystemService(InputMethodManager.class);
        prefs = new Preferences(this);

        FrameLayout viewport = new FrameLayout(this);
        ScrollView scroll = new ScrollView(this);
        viewport.addView(scroll, FILL, FILL);
        if (Build.VERSION.SDK_INT >= 30) {
            getWindow().setDecorFitsSystemWindows(false);
            viewport.setOnApplyWindowInsetsListener((v, insets) -> {
                Insets safe = insets.getInsets(WindowInsets.Type.systemBars()
                        | WindowInsets.Type.displayCutout() | WindowInsets.Type.ime());
                v.setPadding(safe.left, safe.top, safe.right, safe.bottom);
                return insets;
            });
        } else viewport.setFitsSystemWindows(true);
        content = column();
        int pad = dp(18);
        content.setPadding(pad, pad, pad, pad);
        scroll.addView(content);
        setContentView(viewport);

        TextView title = label(getString(R.string.app_name), 24, INK);
        title.setTypeface(Typeface.DEFAULT_BOLD);
        title.setCompoundDrawablesWithIntrinsicBounds(R.drawable.icon, 0, 0, 0);
        title.setCompoundDrawablePadding(dp(12));
        content.addView(title);
        status = label("", 14, MUTED);
        status.setPadding(0, dp(14), 0, dp(8));
        content.addView(status);

        LinearLayout actions = new LinearLayout(this);
        content.addView(actions);
        enable = button("1　启用键盘", v -> startActivity(new Intent(Settings.ACTION_INPUT_METHOD_SETTINGS)));
        choose = button("2　切换键盘", v -> methods.showInputMethodPicker());
        actions.addView(enable, new LinearLayout.LayoutParams(0, dp(46), 1));
        actions.addView(new View(this), dp(10), 1);
        actions.addView(choose, new LinearLayout.LayoutParams(0, dp(46), 1));

        group("试一试");
        EditText demo = new EditText(this);
        demo.setHint("在这里试写，不保存内容");
        demo.setTextColor(INK);
        demo.setHintTextColor(MUTED);
        demo.setTextSize(18);
        demo.setInputType(InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_FLAG_MULTI_LINE);
        demo.setMaxLines(4);
        demo.setSaveEnabled(false);
        demo.setImportantForAutofill(View.IMPORTANT_FOR_AUTOFILL_NO);
        section.addView(demo, FILL, WRAP);
        // Resize the viewport itself. A ScrollView with bottom padding can
        // still treat a focused field underneath the keyboard as visible.
        scroll.addOnLayoutChangeListener((v, l, t, r, b, ol, ot, or, ob) -> {
            if (!demo.isFocused() || b - t == ob - ot) return;
            Rect field = new Rect(0, 0, demo.getWidth(), demo.getHeight() + dp(12));
            scroll.offsetDescendantRectToMyCoords(demo, field);
            int offset = Math.min(field.top, field.bottom - scroll.getHeight());
            if (offset > scroll.getScrollY()) scroll.scrollTo(0, offset);
        });
        TextView tip = label("斜滑选键，松手输入，滑回原点取消。\n"
                + "在 78 / UI 组向左下滑出 U。方向键可长按。", 13, MUTED);
        tip.setLineSpacing(dp(2), 1f);
        tip.setPadding(0, dp(4), 0, dp(8));
        section.addView(tip);

        group("输入");
        option("拼音方案", "scheme", prefs.scheme, prefs.schemes.keySet().toArray(),
                prefs.schemes.values().toArray(new String[0]));
        option("中文标点", "punct", prefs.punctuation,
                new String[]{"zh", "tw", "en"}, new String[]{"简体引号", "繁体引号", "英文标点"});
        option("放大镜", "lens", prefs.lens, new Integer[]{0, 1, 2},
                new String[]{"侧上方", "固定居中", "邻键对照"});
        option("滑动距离", "distance", prefs.distance, new Integer[]{9, 13, 18},
                new String[]{"短", "标准", "长"});
        option("按键振动", "haptic", prefs.haptic, new Boolean[]{false, true},
                new String[]{"关闭", "跟随系统"});

        TextView about = button("离线输入   ·   开源许可与数据来源   ›", v -> licenses());
        about.setTextColor(GREEN);
        about.setTextSize(14);
        content.addView(about, FILL, dp(52));
    }

    @Override protected void onResume() {
        super.onResume();
        updateStatus();
    }

    @Override public void onWindowFocusChanged(boolean focused) {
        super.onWindowFocusChanged(focused);
        // The system picker is a dialog and may not pause this activity.
        if (focused) updateStatus();
    }

    private void updateStatus() {
        boolean enabled = false;
        for (InputMethodInfo info : methods.getEnabledInputMethodList())
            if (getPackageName().equals(info.getPackageName())) enabled = true;
        String id = Settings.Secure.getString(getContentResolver(), Settings.Secure.DEFAULT_INPUT_METHOD);
        boolean active = id != null && new ComponentName(this, ImeService.class)
                .equals(ComponentName.unflattenFromString(id));
        status.setText(active ? "正在使用手自笔录" : enabled ? "已启用，请切换到手自笔录" :
                "先在系统设置中启用手自笔录，再返回这里切换。");
        styleButton(enable, !enabled);
        styleButton(choose, enabled && !active);
        choose.setEnabled(enabled);
        choose.setAlpha(enabled ? 1 : .55f);
    }

    private void group(String caption) {
        TextView h = label(caption, 14, GREEN);
        h.setTypeface(Typeface.DEFAULT_BOLD);
        h.setPadding(dp(2), dp(20), 0, dp(6));
        content.addView(h);
        section = column();
        section.setPadding(dp(16), dp(6), dp(16), dp(6));
        section.setBackground(rounded(0xffffffff));
        content.addView(section, FILL, WRAP);
    }

    private void option(String title, String key, Object value, Object[] values, String[] labels) {
        LinearLayout row = new LinearLayout(this);
        row.setGravity(Gravity.CENTER_VERTICAL);
        row.addView(label(title, 16, INK), new LinearLayout.LayoutParams(0, WRAP, 1));
        TextView current = label("", 15, MUTED);
        row.addView(current);
        row.addView(label("   ›", 20, MUTED));
        section.addView(row, FILL, dp(48));
        int index = Math.max(0, Arrays.asList(values).indexOf(value));
        current.setText(labels[index]);
        row.setTag(index);
        row.setOnClickListener(v -> new AlertDialog.Builder(this)
                .setTitle(title)
                .setSingleChoiceItems(labels, (Integer) row.getTag(), (dialog, which) -> {
                    prefs.save(key, values[which]);
                    current.setText(labels[which]);
                    row.setTag(which);
                    dialog.dismiss();
                })
                .show());
    }

    private void licenses() {
        try {
            StringBuilder text = new StringBuilder();
            for (String file : new String[]{"NOTICE.md", "LICENSE", "fast_float.txt", "mio.txt",
                    "unordered_dense.txt", "yyjson.txt", "libc++.txt"}) {
                text.append(file).append("\n\n");
                try (BufferedReader input = new BufferedReader(new InputStreamReader(
                        getAssets().open("licenses/" + file), StandardCharsets.UTF_8))) {
                    String line;
                    while ((line = input.readLine()) != null) text.append(line).append('\n');
                }
                text.append('\n');
            }
            new AlertDialog.Builder(this).setTitle("开源许可与数据来源").setMessage(text)
                    .setPositiveButton("关闭", null).show();
        } catch (IOException e) {
            Toast.makeText(this, "许可文件不可用", Toast.LENGTH_SHORT).show();
        }
    }

    private TextView label(String text, int size, int color) {
        TextView v = new TextView(this);
        v.setText(text);
        v.setTextColor(color);
        v.setTextSize(size);
        v.setGravity(Gravity.CENTER_VERTICAL);
        return v;
    }

    private TextView button(String text, View.OnClickListener listener) {
        TextView button = label(text, 15, INK);
        button.setGravity(Gravity.CENTER);
        button.setOnClickListener(listener);
        return button;
    }

    private void styleButton(TextView button, boolean primary) {
        button.setBackground(rounded(primary ? GREEN : 0xffd9e9e3));
        button.setTextColor(primary ? 0xffffffff : GREEN);
    }

    private GradientDrawable rounded(int color) {
        GradientDrawable bg = new GradientDrawable();
        bg.setColor(color);
        bg.setCornerRadius(dp(14));
        return bg;
    }

    private LinearLayout column() {
        LinearLayout l = new LinearLayout(this);
        l.setOrientation(LinearLayout.VERTICAL);
        return l;
    }

    private int dp(int n) { return Math.round(n * getResources().getDisplayMetrics().density); }
}
