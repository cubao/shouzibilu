// SPDX-License-Identifier: GPL-3.0-only
package com.cubao.shouzibilu;

import android.content.Context;
import android.graphics.Typeface;
import android.text.SpannableString;
import android.text.Spanned;
import android.text.TextUtils;
import android.text.style.ForegroundColorSpan;
import android.text.style.RelativeSizeSpan;
import android.util.TypedValue;
import android.view.Gravity;
import android.view.View;
import android.widget.HorizontalScrollView;
import android.widget.LinearLayout;
import android.widget.TextView;

// Stays the same height while typing, so a thumb never has to chase the keys.
final class CandidateBar extends LinearLayout {
    interface Listener {
        void pickKeyboard();
        void settings();
        void hide();
        void page(boolean forward);
        void select(NativeIme.Result result, int index);
    }

    private final Listener listener;
    private final LinearLayout idle, composing, choices;
    private final TextView status, preedit, prev, next, page;
    private final HorizontalScrollView scroll;
    private final int ink, accent, muted;
    private NativeIme.Result shown;

    CandidateBar(Context context, boolean dark, Listener listener) {
        super(context);
        this.listener = listener;
        ink = dark ? 0xfff0f6f4 : 0xff193539;
        muted = dark ? 0xffb7cbc9 : 0xff506864;
        accent = dark ? 0xff80dcc5 : 0xff006d61;
        setBackgroundColor(dark ? 0xff202c2f : 0xfff4f8f6);
        setLayoutDirection(LAYOUT_DIRECTION_LTR);
        idle = new LinearLayout(context);
        addView(idle, fill());
        idle.addView(action("切换", "选择系统键盘", v -> listener.pickKeyboard()), width(58));
        status = text(14, ink);
        status.setEllipsize(TextUtils.TruncateAt.END);
        status.setOnClickListener(v -> listener.settings());
        idle.addView(status, flex());
        idle.addView(action("设置", "手自笔录设置", v -> listener.settings()), width(54));
        idle.addView(action("收起", "收起键盘", v -> listener.hide()), width(54));

        composing = new LinearLayout(context);
        addView(composing, fill());
        LinearLayout column = new LinearLayout(context);
        column.setOrientation(VERTICAL);
        composing.addView(column, flex());
        LinearLayout code = new LinearLayout(context);
        preedit = text(15, accent);
        preedit.setTypeface(Typeface.MONOSPACE);
        preedit.setGravity(Gravity.CENTER_VERTICAL | Gravity.START);
        preedit.setPadding(dp(12), 0, 0, 0);
        preedit.setEllipsize(TextUtils.TruncateAt.START);
        code.addView(preedit, flex());
        page = text(12, muted);
        code.addView(page, width(40));
        column.addView(code, new LayoutParams(-1, dp(23)));
        scroll = new HorizontalScrollView(context);
        scroll.setHorizontalScrollBarEnabled(false);
        choices = new LinearLayout(context);
        scroll.addView(choices, new HorizontalScrollView.LayoutParams(-2, -1));
        column.addView(scroll, new LayoutParams(-1, 0, 1));
        prev = action("‹", "上一页", v -> listener.page(false));
        next = action("›", "下一页", v -> listener.page(true));
        prev.setTextSize(TypedValue.COMPLEX_UNIT_DIP, 28);
        next.setTextSize(TypedValue.COMPLEX_UNIT_DIP, 28);
        composing.addView(prev, width(37));
        composing.addView(next, width(37));
        composing.setVisibility(GONE);
    }

    void show(NativeIme.Result state, String title) {
        boolean active = state != null && !state.preedit.isEmpty();
        idle.setVisibility(active ? GONE : VISIBLE);
        composing.setVisibility(active ? VISIBLE : GONE);
        status.setText(title);
        if (shown == state) return;
        shown = state;
        choices.removeAllViews();
        preedit.setText(active ? state.preedit : "");
        if (!active) return;
        boolean multiple = state.pages > 1;
        page.setText(multiple ? state.page + "/" + state.pages : "");
        prev.setVisibility(multiple ? VISIBLE : GONE);
        next.setVisibility(multiple ? VISIBLE : GONE);
        prev.setEnabled(state.page > 1);
        next.setEnabled(state.page < state.pages);
        prev.setAlpha(prev.isEnabled() ? 1 : .3f);
        next.setAlpha(next.isEnabled() ? 1 : .3f);
        for (int i = 0; i < state.candidates.length; i++) {
            int index = i;
            TextView item = text(20, i == 0 ? accent : ink);
            if (i == 0) item.setTypeface(Typeface.DEFAULT_BOLD);
            SpannableString choice = new SpannableString((i + 1) + " " + state.candidates[i]);
            choice.setSpan(new RelativeSizeSpan(.55f), 0, 2, Spanned.SPAN_EXCLUSIVE_EXCLUSIVE);
            choice.setSpan(new ForegroundColorSpan(muted), 0, 2, Spanned.SPAN_EXCLUSIVE_EXCLUSIVE);
            item.setText(choice);
            item.setMinWidth(dp(46));
            item.setPadding(dp(8), 0, dp(8), 0);
            item.setOnClickListener(v -> listener.select(state, index));
            choices.addView(item, new LayoutParams(-2, -1));
        }
        if (state.candidates.length == 0) {
            TextView literal = text(14, muted);
            literal.setPadding(dp(12), 0, 0, 0);
            literal.setText("继续输入，或按回车保留原文");
            choices.addView(literal, new LayoutParams(-2, -1));
        }
        scroll.scrollTo(0, 0);
    }

    private TextView action(String label, String description, OnClickListener listener) {
        TextView view = text(14, accent);
        view.setContentDescription(description);
        view.setText(label);
        view.setOnClickListener(listener);
        return view;
    }

    private TextView text(int size, int color) {
        TextView view = new TextView(getContext());
        view.setSingleLine();
        view.setTextSize(TypedValue.COMPLEX_UNIT_DIP, size);
        view.setTextColor(color);
        view.setGravity(Gravity.CENTER);
        view.setIncludeFontPadding(false);
        return view;
    }

    private int dp(int n) { return Math.round(n * getResources().getDisplayMetrics().density); }
    private LayoutParams width(int dp) { return new LayoutParams(dp(dp), -1); }
    private static LayoutParams fill() { return new LayoutParams(-1, -1); }
    private static LayoutParams flex() { return new LayoutParams(0, -1, 1); }
}
