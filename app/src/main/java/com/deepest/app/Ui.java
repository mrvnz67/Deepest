package com.deepest.app;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.Context;
import android.content.res.ColorStateList;
import android.graphics.Typeface;
import android.graphics.drawable.GradientDrawable;
import android.graphics.drawable.StateListDrawable;
import android.text.InputType;
import android.text.TextWatcher;
import android.text.Editable;
import android.util.TypedValue;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
import android.view.Window;
import android.widget.EditText;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.SeekBar;
import android.widget.Switch;
import android.widget.TextView;
import android.view.inputmethod.EditorInfo;
import android.view.inputmethod.InputMethodManager;

public final class Ui {
    private Ui() {}

    public static final int BG = 0xFF05080D;
    public static final int PANEL = 0xFF0A1019;
    public static final int PANEL2 = 0xFF070B12;
    public static final int HOVER = 0xFF0F1824;
    public static final int INSET = 0xFF03060A;
    public static final int BORDER = 0xFF111B27;
    public static final int BORDER_SOFT = 0xFF1C2C3F;
    public static final int ROW_ACTIVE = 0xFF0D2237;
    public static final int ACCENT = 0xFF2F6F9E;
    public static final int ACCENT_SOFT = 0xFF6A9CC4;
    public static final int ACCENT_DEEP = 0xFF0C2638;
    public static final int TEXT = 0xFFE6EBF0;
    public static final int TEXT_SECONDARY = 0xFFA8B4C0;
    public static final int MUTED = 0xFF6F7D8C;
    public static final int TABLE_TEXT = 0xFFFFFFFF;
    public static final int TABLE_TEXT2 = 0xFFDCE6F0;
    public static final int TABLE_HEAD = 0xFFB5C7D9;
    public static final int SUCCESS = 0xFF3F8F6E;
    public static final int WARN = 0xFFB38A3E;
    public static final int DANGER = 0xFFB5545B;

    private static final float UI_SCALE = 0.86f;
    private static final Typeface MEDIUM = Typeface.create("sans-serif-medium", Typeface.NORMAL);

    public static Typeface medium() {
        return MEDIUM;
    }
    private static float density = 0f;
    private static int screenWdp = 900;
    private static int screenHdp = 420;
    private static int screenWpx = 2400;
    private static int screenHpx = 1080;

    public static void init(Context c) {
        android.util.DisplayMetrics dm = c.getResources().getDisplayMetrics();
        density = dm.density > 0f ? dm.density : 3f;
        screenWpx = dm.widthPixels;
        screenHpx = dm.heightPixels;
        screenWdp = Math.round(dm.widthPixels / density);
        screenHdp = Math.round(dm.heightPixels / density);
    }

    public static boolean compact() {
        return screenWdp < 700;
    }

    public static int widthPx() {
        return screenWpx;
    }

    public static int heightPx() {
        return screenHpx;
    }

    public static int widthDp() {
        return screenWdp;
    }

    public static float contentDp() {
        float unit = density * UI_SCALE;
        return unit > 0f ? screenWpx / unit : screenWdp;
    }

    public static int heightDp() {
        return screenHdp;
    }

    public static int contentWidthDp() {
        return Math.max(320, screenWdp - 20);
    }

    public static TextView singleLine(TextView t) {
        t.setSingleLine(true);
        t.setEllipsize(android.text.TextUtils.TruncateAt.END);
        return t;
    }

    public static int dp(float v) {
        if (density == 0f) density = 3f;
        return Math.round(v * density * UI_SCALE);
    }

    public static int dp2(float v) {
        if (density == 0f) density = 3f;
        return Math.round(v * density * UI_SCALE);
    }

    public static float sp(float v) {
        return v * UI_SCALE;
    }

    public static GradientDrawable shape(int fill, float radiusDp, int strokeColor, float strokeDp) {
        GradientDrawable g = new GradientDrawable();
        g.setColor(fill);
        float r = Math.max(0f, Math.min(radiusDp, 24f));
        g.setCornerRadius(dp(r));
        if (strokeDp > 0f) g.setStroke(Math.max(1, dp(strokeDp)), strokeColor);
        return g;
    }

    public static GradientDrawable shape(int fill, int radiusDp) {
        return shape(fill, radiusDp, 0, 0f);
    }

    public static StateListDrawable pressable(int fill, int pressed, float radiusDp, int stroke, float strokeDp) {
        StateListDrawable d = new StateListDrawable();
        d.addState(new int[]{android.R.attr.state_pressed}, shape(pressed, radiusDp, stroke, strokeDp));
        d.addState(new int[]{android.R.attr.state_focused}, shape(pressed, radiusDp, stroke, strokeDp));
        d.addState(new int[]{}, shape(fill, radiusDp, stroke, strokeDp));
        return d;
    }

    public static LinearLayout col(Context c) {
        LinearLayout l = new LinearLayout(c);
        l.setOrientation(LinearLayout.VERTICAL);
        return l;
    }

    public static LinearLayout row(Context c) {
        LinearLayout l = new LinearLayout(c);
        l.setOrientation(LinearLayout.HORIZONTAL);
        l.setGravity(Gravity.CENTER_VERTICAL);
        return l;
    }

    public static LinearLayout.LayoutParams lp(int w, int h) {
        return new LinearLayout.LayoutParams(w, h);
    }

    public static LinearLayout.LayoutParams lp(int w, int h, float weight) {
        return new LinearLayout.LayoutParams(w, h, weight);
    }

    public static LinearLayout.LayoutParams matchWidth() {
        return new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
    }

    public static LinearLayout.LayoutParams match() {
        return new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT);
    }

    public static void margins(View v, int l, int t, int r, int b) {
        ViewGroup.LayoutParams p = v.getLayoutParams();
        if (p instanceof LinearLayout.LayoutParams) {
            ((LinearLayout.LayoutParams) p).setMargins(dp(l), dp(t), dp(r), dp(b));
        } else if (p instanceof ViewGroup.MarginLayoutParams) {
            ((ViewGroup.MarginLayoutParams) p).setMargins(dp(l), dp(t), dp(r), dp(b));
        }
        v.setLayoutParams(p);
    }

    public static TextView text(Context c, String s, float sp, int color, boolean bold) {
        TextView t = new TextView(c);
        t.setText(s);
        t.setTextSize(sp * UI_SCALE);
        t.setTextColor(color);
        t.setTypeface(bold ? MEDIUM : Typeface.DEFAULT);
        t.setFontFeatureSettings("tnum");
        t.setIncludeFontPadding(false);
        return t;
    }

    public static TextView label(Context c, String s, int color, float sp) {
        return text(c, s, sp, color, false);
    }

    public static TextView bold(Context c, String s, int color, float sp) {
        return text(c, s, sp, color, true);
    }

    public static TextView hint(Context c, String s) {
        TextView t = text(c, s, 11f, MUTED, false);
        t.setLineSpacing(dp(2f), 1f);
        return t;
    }

    public static TextView section(Context c, String s) {
        TextView t = text(c, s, 11f, MUTED, true);
        t.setPadding(0, dp(2), 0, dp(4));
        return t;
    }

    public static View divider(Context c) {
        View v = new View(c);
        v.setBackgroundColor(BORDER);
        v.setLayoutParams(new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, Math.max(1, dp(1))));
        return v;
    }

    public static TextView button(Context c, String label, boolean accent, boolean danger) {
        int base, pressed, stroke;
        if (danger) {
            base = 0xFF2A1418;
            pressed = 0xFF3E1C22;
            stroke = 0xFF6B3036;
        } else if (accent) {
            base = ACCENT_DEEP;
            pressed = 0xFF12364E;
            stroke = ACCENT;
        } else {
            base = 0xFF0C131D;
            pressed = HOVER;
            stroke = BORDER_SOFT;
        }
        TextView b = text(c, label, 12f, accent ? 0xFFD6E8F2 : TEXT, true);
        b.setGravity(Gravity.CENTER);
        b.setPadding(dp(12), dp(6), dp(12), dp(6));
        b.setMinHeight(dp(32));
        b.setBackground(pressable(base, pressed, 8f, stroke, 1f));
        b.setClickable(true);
        b.setFocusable(true);
        return b;
    }

    public static void bindIme(final EditText e) {
        e.setOnClickListener(v -> showIme(v));
    }

    private static void showIme(final View v) {
        v.post(() -> {
            if (v.isFocused()) {
                InputMethodManager imm = (InputMethodManager) v.getContext().getSystemService(Context.INPUT_METHOD_SERVICE);
                if (imm != null) imm.showSoftInput(v, InputMethodManager.SHOW_IMPLICIT);
            }
        });
    }

    public static EditText input(Context c, String hintText) {
        EditText e = new EditText(c);
        e.setHint(hintText);
        e.setHintTextColor(0xFF556575);
        e.setTextColor(TEXT);
        e.setTextSize(13f * UI_SCALE);
        e.setSingleLine(true);
        e.setImeOptions(EditorInfo.IME_FLAG_NO_FULLSCREEN | EditorInfo.IME_FLAG_NO_EXTRACT_UI);
        e.setBackground(shape(INSET, 8f, BORDER_SOFT, 1f));
        e.setPadding(dp(10), dp(6), dp(10), dp(6));
        e.setMinHeight(dp(32));
        e.setSelectAllOnFocus(false);
        bindIme(e);
        return e;
    }

    public static EditText inputValue(Context c, String hintText, String value) {
        EditText e = input(c, hintText);
        if (value != null) e.setText(value);
        return e;
    }

    public static EditText numberInput(Context c, String hintText, int value) {
        EditText e = input(c, hintText);
        e.setInputType(InputType.TYPE_CLASS_NUMBER);
        e.setText(String.valueOf(value));
        return e;
    }

    public interface IntSink {
        void set(int value);
    }

    public interface TextSink {
        void set(String value);
    }

    public static void bindText(EditText e, TextSink sink) {
        e.addTextChangedListener(new TextWatcher() {
            @Override public void beforeTextChanged(CharSequence s, int start, int count, int after) {}
            @Override public void onTextChanged(CharSequence s, int start, int before, int count) {}
            @Override public void afterTextChanged(Editable s) {
                sink.set(s.toString());
            }
        });
        e.setOnFocusChangeListener((v, hasFocus) -> {
            if (!hasFocus) sink.set(e.getText().toString());
        });
    }

    public static void bindInt(EditText e, IntSink sink) {
        e.addTextChangedListener(new TextWatcher() {
            @Override public void beforeTextChanged(CharSequence s, int start, int count, int after) {}
            @Override public void onTextChanged(CharSequence s, int start, int before, int count) {}
            @Override public void afterTextChanged(Editable s) {
                String t = s.toString().trim();
                if (t.isEmpty()) return;
                try {
                    int v = Integer.parseInt(t);
                    sink.set(v);
                } catch (Exception ignored) {}
            }
        });
    }

    public static EditText intField(Context c, int value, IntSink sink) {
        EditText e = numberInput(c, "", value);
        bindInt(e, sink);
        return e;
    }

    public static EditText intFieldLabeled(Context c, String hintText, int value, IntSink sink) {
        EditText e = input(c, hintText);
        e.setInputType(InputType.TYPE_CLASS_NUMBER);
        e.setText(String.valueOf(value));
        bindInt(e, sink);
        return e;
    }

    public static Switch switchView(Context c, boolean checked) {
        Switch sw = new Switch(c);
        sw.setChecked(checked);
        int[][] states = new int[][]{
                new int[]{android.R.attr.state_checked},
                new int[]{}
        };
        ColorStateList thumb = new ColorStateList(states, new int[]{ACCENT_SOFT, 0xFF5C6B7E});
        ColorStateList track = new ColorStateList(states, new int[]{ACCENT_DEEP, 0xFF101B28});
        sw.setThumbTintList(thumb);
        sw.setTrackTintList(track);
        sw.setPadding(0, 0, 0, 0);
        return sw;
    }

    public static LinearLayout toggleRow(Context c, String label, boolean checked, java.util.function.Consumer<Boolean> onChange) {
        LinearLayout r = row(c);
        r.setPadding(0, dp(3), 0, dp(3));
        TextView l = label(c, label, TEXT_SECONDARY, 13f);
        r.addView(l, lp(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f));
        Switch sw = switchView(c, checked);
        sw.setOnCheckedChangeListener((b, v) -> onChange.accept(v));
        r.addView(sw, lp(ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT));
        return r;
    }

    public static LinearLayout card(Context c) {
        LinearLayout card = col(c);
        card.setBackground(shape(PANEL, 12f, BORDER, 1f));
        card.setPadding(dp(12), dp(12), dp(12), dp(12));
        return card;
    }

    public static LinearLayout cardInset(Context c) {
        LinearLayout card = col(c);
        card.setBackground(shape(INSET, 8f, BORDER, 1f));
        card.setPadding(dp(10), dp(8), dp(10), dp(8));
        return card;
    }

    public static ScrollView scroll(Context c, View child) {
        ScrollView sv = new ScrollView(c);
        sv.setFillViewport(true);
        sv.setVerticalScrollBarEnabled(false);
        sv.addView(child, new ScrollView.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT));
        return sv;
    }

    public static SeekBar seekBar(Context c, int min, int max, int value, IntSink onChange) {
        int range = max - min;
        SeekBar sb = new SeekBar(c);
        sb.setMax(Math.max(1, range));
        sb.setProgress(Math.max(0, Math.min(range, value - min)));
        sb.setProgressTintList(ColorStateList.valueOf(ACCENT_SOFT));
        sb.setThumbTintList(ColorStateList.valueOf(ACCENT_SOFT));
        sb.setProgressBackgroundTintList(ColorStateList.valueOf(0xFF152333));
        sb.setOnSeekBarChangeListener(new SeekBar.OnSeekBarChangeListener() {
            @Override public void onProgressChanged(SeekBar seekBar, int progress, boolean fromUser) {
                onChange.set(min + progress);
            }
            @Override public void onStartTrackingTouch(SeekBar seekBar) {}
            @Override public void onStopTrackingTouch(SeekBar seekBar) {}
        });
        return sb;
    }

    public static LinearLayout labeledSeek(Context c, String label, int min, int max, int value, IntSink onChange) {
        LinearLayout box = col(c);
        LinearLayout head = row(c);
        TextView l = label(c, label, TEXT_SECONDARY, 12f);
        TextView v = bold(c, String.valueOf(value), ACCENT_SOFT, 12f);
        head.addView(l, lp(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f));
        head.addView(v);
        box.addView(head, matchWidth());
        SeekBar sb = seekBar(c, min, max, value, val -> {
            v.setText(String.valueOf(val));
            onChange.set(val);
        });
        box.addView(sb, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, dp(30)));
        return box;
    }

    public static LinearLayout fieldRow(Context c, String label, View field, int labelWidthDp) {
        LinearLayout r = row(c);
        TextView l = label(c, label, TEXT_SECONDARY, 12f);
        r.addView(l, lp(labelWidthDp > 0 ? dp(labelWidthDp) : 0, ViewGroup.LayoutParams.WRAP_CONTENT, labelWidthDp > 0 ? 0f : 1f));
        LinearLayout.LayoutParams flp = lp(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f);
        flp.leftMargin = dp(8);
        r.addView(field, flp);
        return r;
    }

    public static AlertDialog dialog(Activity act, String title, View content) {
        AlertDialog.Builder b = new AlertDialog.Builder(act, R.style.DeepDialogTheme);
        if (title != null && !title.isEmpty()) {
            LinearLayout head = row(act);
            head.setPadding(dp(16), dp(12), dp(16), dp(4));
            head.addView(bold(act, title, TEXT, 15f));
            b.setCustomTitle(head);
        }
        if (content != null) {
            content.setFocusable(true);
            content.setFocusableInTouchMode(true);
        }
        b.setView(content);
        AlertDialog d = b.create();
        d.setOnShowListener(dialogInterface -> {
            Window w = d.getWindow();
            if (w != null) {
                w.setBackgroundDrawable(shape(PANEL, 14f, BORDER_SOFT, 1f));
                int wpx = Math.min(dp(560), (int) (act.getResources().getDisplayMetrics().widthPixels * 0.92f));
                w.setLayout(wpx, ViewGroup.LayoutParams.WRAP_CONTENT);
                w.setSoftInputMode(android.view.WindowManager.LayoutParams.SOFT_INPUT_ADJUST_RESIZE);
            }
        });
        return d;
    }

    public static TextView chip(Context c, String s, int color) {
        TextView t = text(c, s, 10.5f, color, true);
        t.setTypeface(Typeface.MONOSPACE);
        t.setPadding(dp(8), dp(4), dp(8), dp(4));
        t.setBackground(shape(PANEL2, 6f, BORDER, 1f));
        return t;
    }
}
