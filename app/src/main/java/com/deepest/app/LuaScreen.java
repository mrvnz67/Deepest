package com.deepest.app;

import android.app.AlertDialog;
import android.graphics.Typeface;
import android.text.Editable;
import android.text.InputType;
import android.text.SpannableStringBuilder;
import android.text.Spanned;
import android.text.TextWatcher;
import android.text.style.ForegroundColorSpan;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
import android.widget.CheckBox;
import android.widget.EditText;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;

import java.util.Arrays;
import java.util.HashSet;
import java.util.List;
import java.util.Locale;
import java.util.Set;

public class LuaScreen implements TabScreen {
    private static final int CLR_KEYWORD = 0xFF6A9CC4;
    private static final int CLR_STRING = 0xFF8FBF8F;
    private static final int CLR_NUMBER = 0xFFB38A3E;
    private static final int CLR_BUILTIN = 0xFFD6E8F2;
    private static final Set<String> LUA_KEYWORDS = new HashSet<>(Arrays.asList(
            "and", "break", "do", "else", "elseif", "end", "false", "for", "function", "goto", "if",
            "in", "local", "nil", "not", "or", "repeat", "return", "then", "true", "until", "while"));
    private static final Set<String> LUA_BUILTINS = new HashSet<>(Arrays.asList(
            "bot", "print", "timer", "game", "os", "string", "table", "math", "require"));

    private final MainActivity act;
    private static boolean selectAllBots = false;
    private static int moduleTab = 0;
    private static String globalScript = "";

    private LinearLayout host;
    private TextView pickerLabel;
    private EditText editor;
    private TextView metaView;
    private TextView statusView;
    private TextView luaStateView;
    private TextView logsView;
    private ScrollView logsScroll;
    private String logsSig = "";
    private String builtKey = "";
    private String statusMsg = "";
    private boolean syncingScript = false;
    private boolean globalMode = false;
    private boolean highlighting = false;

    private static final class LuaSpan extends ForegroundColorSpan {
        LuaSpan(int color) {
            super(color);
        }
    }

    public LuaScreen(MainActivity act) {
        this.act = act;
    }

    private boolean isGlobal() {
        return globalMode || act.selectedBot() < 0;
    }

    private String currentKey() {
        if (isGlobal()) return "global";
        int idx = act.selectedBot();
        Snapshot.BotInfo b = act.snap.bots.get(idx);
        return idx + "|" + b.id + "|" + b.name;
    }

    @Override
    public View build() {
        LinearLayout root = Ui.col(act);
        root.setBackgroundColor(Ui.BG);
        root.setPadding(Ui.dp(12), Ui.dp(12), Ui.dp(12), Ui.dp(12));

        LinearLayout card = Ui.card(act);
        LinearLayout.LayoutParams clp = Ui.lp(0, 0, 1f);
        card.setLayoutParams(clp);

        LinearLayout header = Ui.row(act);
        TextView sectionTitle = Ui.section(act, "Lua executor");
        Ui.singleLine(sectionTitle);
        header.addView(sectionTitle, Ui.lp(0, ViewGroup.LayoutParams.WRAP_CONTENT, 0.55f));
        CheckBox all = new CheckBox(act);
        all.setText("Select all");
        all.setTextColor(Ui.TEXT_SECONDARY);
        all.setTextSize(12f);
        all.setChecked(selectAllBots);
        all.setButtonTintList(android.content.res.ColorStateList.valueOf(Ui.ACCENT_SOFT));
        all.setOnCheckedChangeListener((b, v) -> {
            selectAllBots = v;
            if (pickerLabel != null) pickerLabel.setVisibility(v ? View.GONE : View.VISIBLE);
        });
        header.addView(all);
        pickerLabel = Ui.input(act, "Select bot");
        pickerLabel.setClickable(true);
        pickerLabel.setOnClickListener(v -> showBotPicker());
        Ui.singleLine(pickerLabel);
        LinearLayout.LayoutParams plp = Ui.lp(0, Ui.dp(30), 0.45f);
        plp.leftMargin = Ui.dp(8);
        pickerLabel.setVisibility(selectAllBots ? View.GONE : View.VISIBLE);
        header.addView(pickerLabel, plp);
        card.addView(header, Ui.matchWidth());
        card.addView(Ui.divider(act));

        host = Ui.col(act);
        host.setLayoutParams(new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, 0, 1f));
        card.addView(host, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, 0, 1f));
        root.addView(card, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, 0, 1f));
        builtKey = "";
        return root;
    }

    private void rebuild() {
        if (host == null) return;
        host.removeAllViews();
        final boolean global = isGlobal();
        Snapshot.BotInfo b = null;
        if (!global) {
            int idx = act.selectedBot();
            if (idx < 0 || idx >= act.snap.bots.size()) return;
            b = act.snap.bots.get(idx);
        }
        builtKey = currentKey();
        if (pickerLabel != null) {
            if (global) pickerLabel.setText("Global (no bot)");
            else pickerLabel.setText(b.name == null || b.name.isEmpty() ? "(unnamed)" : b.name);
        }

        LinearLayout infoRow = Ui.row(act);
        infoRow.setPadding(0, Ui.dp(6), 0, Ui.dp(4));
        String title = global ? "Global executor (no bot)" : (b.name == null || b.name.isEmpty() ? "(unnamed)" : b.name);
        infoRow.addView(Ui.bold(act, title, Ui.TEXT, 12.5f));
        metaView = Ui.text(act, "", 11f, Ui.MUTED, false);
        metaView.setTypeface(Typeface.MONOSPACE);
        LinearLayout.LayoutParams mlp = Ui.lp(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f);
        mlp.leftMargin = Ui.dp(10);
        infoRow.addView(metaView, mlp);
        luaStateView = Ui.bold(act, global ? "Lua: Global" : ("Lua: " + b.luaStatus), Ui.ACCENT_SOFT, 11.5f);
        infoRow.addView(luaStateView);
        host.addView(infoRow, Ui.matchWidth());
        host.addView(spaceY(4));

        editor = new EditText(act);
        editor.setBackground(Ui.shape(Ui.INSET, 8f, Ui.BORDER_SOFT, 1f));
        editor.setTextColor(Ui.TEXT);
        editor.setHintTextColor(Ui.MUTED);
        editor.setHint("-- Lua script");
        editor.setTextSize(12f);
        editor.setTypeface(Typeface.MONOSPACE);
        editor.setGravity(Gravity.TOP | Gravity.START);
        editor.setInputType(InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_FLAG_MULTI_LINE | InputType.TYPE_TEXT_FLAG_NO_SUGGESTIONS);
        editor.setHorizontallyScrolling(false);
        editor.setPadding(Ui.dp(8), Ui.dp(8), Ui.dp(8), Ui.dp(8));
        editor.setLineSpacing(Ui.dp(2), 1f);
        String script;
        if (global) {
            script = globalScript;
            if (script == null || script.isEmpty()) {
                script = "-- Global Lua script (no bot selected)\n-- addBot({ name='ltoken', display='name', mac='...', rid='...', wk='...', hash='...' })\n";
            }
        } else {
            script = b.luaScript;
            if (script == null || script.isEmpty()) {
                script = "-- Lua script for " + (b.name == null ? "bot" : b.name) + "\nbot.log('hello from bot executor')\n";
            }
        }
        syncingScript = true;
        editor.setText(script);
        syncingScript = false;
        editor.addTextChangedListener(new TextWatcher() {
            @Override public void beforeTextChanged(CharSequence s, int start, int count, int after) {}
            @Override public void onTextChanged(CharSequence s, int start, int before, int count) {}
            @Override public void afterTextChanged(Editable s) {
                if (!highlighting) {
                    if (global) globalScript = s.toString();
                    applyHighlight();
                    updateMeta();
                }
            }
        });
        applyHighlight();
        host.addView(editor, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, 0, 1f));
        host.addView(spaceY(8));

        LinearLayout actions = Ui.row(act);
        TextView run = Ui.button(act, "Run Script", true, false);
        run.setOnClickListener(v -> runScript());
        actions.addView(run);
        TextView clear = Ui.button(act, "Clear", false, false);
        LinearLayout.LayoutParams clp = Ui.lp(ViewGroup.LayoutParams.WRAP_CONTENT, Ui.dp(32));
        clp.leftMargin = Ui.dp(8);
        clear.setOnClickListener(v -> {
            if (editor != null) editor.setText("");
            statusMsg = "Draft cleared.";
            updateMeta();
        });
        actions.addView(clear, clp);
        statusView = Ui.text(act, statusMsg, 11.5f, Ui.SUCCESS, false);
        LinearLayout.LayoutParams slp = Ui.lp(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f);
        slp.leftMargin = Ui.dp(10);
        actions.addView(statusView, slp);
        host.addView(actions, Ui.matchWidth());
        host.addView(spaceY(8));
        host.addView(buildLogsPanel(), new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, Ui.dp(118)));
        logsSig = "";
        updateMeta();
        updateLogs();
    }

    private View buildLogsPanel() {
        LinearLayout panel = Ui.col(act);
        panel.setBackground(Ui.shape(Ui.INSET, 8f, Ui.BORDER_SOFT, 1f));
        panel.setPadding(Ui.dp(8), Ui.dp(6), Ui.dp(8), Ui.dp(6));
        LinearLayout head = Ui.row(act);
        head.addView(Ui.bold(act, "Logs", Ui.ACCENT_SOFT, 11.5f));
        TextView hint = Ui.label(act, "print \u00B7 log \u00B7 error", Ui.MUTED, 10f);
        LinearLayout.LayoutParams hlp = Ui.lp(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f);
        hlp.leftMargin = Ui.dp(8);
        head.addView(hint, hlp);
        panel.addView(head, Ui.matchWidth());
        logsScroll = new ScrollView(act);
        logsScroll.setVerticalScrollBarEnabled(false);
        logsView = Ui.text(act, "", 10.5f, Ui.TEXT_SECONDARY, false);
        logsView.setTypeface(Typeface.MONOSPACE);
        logsView.setLineSpacing(Ui.dp(1.5f), 1f);
        logsView.setPadding(0, Ui.dp(4), 0, 0);
        logsScroll.addView(logsView);
        panel.addView(logsScroll, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, 0, 1f));
        return panel;
    }

    private static boolean isErrorLog(String line) {
        return line.toLowerCase(Locale.US).contains("error") || line.toLowerCase(Locale.US).contains("failed");
    }

    private void updateLogs() {
        if (logsView == null) return;
        List<String> src;
        if (isGlobal()) {
            src = act.snap.globalLuaLogs;
        } else {
            int idx = act.selectedBot();
            if (idx < 0 || idx >= act.snap.bots.size()) return;
            src = act.snap.bots.get(idx).logs;
        }
        int start = Math.max(0, src.size() - 150);
        StringBuilder sig = new StringBuilder();
        sig.append(src.size()).append('|');
        if (!src.isEmpty()) sig.append(src.get(src.size() - 1).hashCode());
        if (sig.toString().equals(logsSig)) return;
        logsSig = sig.toString();
        SpannableStringBuilder sb = new SpannableStringBuilder();
        if (src.isEmpty()) {
            sb.append("No logs yet.");
        } else {
            for (int i = start; i < src.size(); ++i) {
                String line = src.get(i);
                int at = sb.length();
                sb.append(line).append('\n');
                if (isErrorLog(line)) {
                    sb.setSpan(new LuaSpan(Ui.DANGER), at, at + line.length(), Spanned.SPAN_EXCLUSIVE_EXCLUSIVE);
                }
            }
        }
        logsView.setText(sb);
        if (logsScroll != null) logsScroll.post(() -> logsScroll.fullScroll(View.FOCUS_DOWN));
    }

    private void applyHighlight() {
        if (editor == null || highlighting) return;
        Editable text = editor.getText();
        if (text == null) return;
        highlighting = true;
        try {
            for (LuaSpan span : text.getSpans(0, text.length(), LuaSpan.class)) text.removeSpan(span);
            String s = text.toString();
            int n = s.length();
            int i = 0;
            while (i < n) {
                char c = s.charAt(i);
                if (c == '-' && i + 1 < n && s.charAt(i + 1) == '-') {
                    int start = i;
                    while (i < n && s.charAt(i) != '\n') ++i;
                    text.setSpan(new LuaSpan(Ui.MUTED), start, i, Spanned.SPAN_EXCLUSIVE_EXCLUSIVE);
                    continue;
                }
                if (c == '"' || c == '\'') {
                    char quote = c;
                    int start = i++;
                    while (i < n) {
                        char d = s.charAt(i++);
                        if (d == '\\' && i < n) {
                            ++i;
                            continue;
                        }
                        if (d == quote || d == '\n') break;
                    }
                    text.setSpan(new LuaSpan(CLR_STRING), start, i, Spanned.SPAN_EXCLUSIVE_EXCLUSIVE);
                    continue;
                }
                if (c >= '0' && c <= '9') {
                    int start = i++;
                    while (i < n) {
                        char d = s.charAt(i);
                        if ((d >= '0' && d <= '9') || (d >= 'a' && d <= 'f') || (d >= 'A' && d <= 'F')
                                || d == 'x' || d == 'X' || d == '.') ++i;
                        else break;
                    }
                    text.setSpan(new LuaSpan(CLR_NUMBER), start, i, Spanned.SPAN_EXCLUSIVE_EXCLUSIVE);
                    continue;
                }
                if (Character.isLetter(c) || c == '_') {
                    int start = i++;
                    while (i < n && (Character.isLetterOrDigit(s.charAt(i)) || s.charAt(i) == '_')) ++i;
                    String word = s.substring(start, i);
                    if (LUA_KEYWORDS.contains(word)) {
                        text.setSpan(new LuaSpan(CLR_KEYWORD), start, i, Spanned.SPAN_EXCLUSIVE_EXCLUSIVE);
                    } else if (LUA_BUILTINS.contains(word)) {
                        text.setSpan(new LuaSpan(CLR_BUILTIN), start, i, Spanned.SPAN_EXCLUSIVE_EXCLUSIVE);
                    }
                    continue;
                }
                ++i;
            }
        } finally {
            highlighting = false;
        }
    }

    private View spaceY(int dp) {
        View v = new View(act);
        v.setLayoutParams(new LinearLayout.LayoutParams(1, Ui.dp(dp)));
        return v;
    }

    private void updateMeta() {
        if (editor == null || metaView == null) return;
        String s = editor.getText().toString();
        int lines = 1;
        for (int i = 0; i < s.length(); ++i) if (s.charAt(i) == '\n') ++lines;
        metaView.setText(lines + " lines \u00B7 " + s.length() + " chars");
        if (statusView != null) statusView.setText(statusMsg);
    }

    private void runScript() {
        if (editor == null) return;
        String script = editor.getText().toString();
        if (selectAllBots && !act.snap.bots.isEmpty()) {
            int okCount = 0;
            for (int i = 0; i < act.snap.bots.size(); ++i) {
                NativeBridge.setBotLuaScript(i, script);
                if (NativeBridge.runBotLua(i, script)) ++okCount;
            }
            statusMsg = "Started Lua on " + okCount + "/" + act.snap.bots.size() + " bots.";
            if (okCount > 0) BotService.ensure(act);
        } else if (isGlobal()) {
            globalScript = script;
            if (NativeBridge.runGlobalLua(script)) {
                statusMsg = "Started global Lua script.";
                BotService.ensure(act);
            } else {
                statusMsg = "Failed to start global Lua script.";
            }
        } else {
            int idx = act.selectedBot();
            if (idx < 0 || idx >= act.snap.bots.size()) return;
            NativeBridge.setBotLuaScript(idx, script);
            if (NativeBridge.runBotLua(idx, script)) {
                statusMsg = "Started Lua script on " + act.snap.bots.get(idx).name + ".";
                BotService.ensure(act);
            } else {
                statusMsg = "Failed to start Lua on " + act.snap.bots.get(idx).name + ".";
            }
        }
        updateMeta();
        act.reload();
    }

    private void showBotPicker() {
        LinearLayout list = Ui.col(act);
        list.setPadding(Ui.dp(12), Ui.dp(6), Ui.dp(12), Ui.dp(10));
        AlertDialog d = act.showDialog("Select Bot", list);
        final boolean curGlobal = isGlobal();
        TextView globalRow = Ui.button(act, "Global (no bot)", curGlobal, false);
        globalRow.setGravity(Gravity.START | Gravity.CENTER_VERTICAL);
        LinearLayout.LayoutParams glp = Ui.matchWidth();
        glp.bottomMargin = Ui.dp(5);
        globalRow.setOnClickListener(v -> {
            d.dismiss();
            globalMode = true;
            builtKey = "";
            refresh();
        });
        list.addView(globalRow, glp);
        for (int i = 0; i < act.snap.bots.size(); ++i) {
            final int idx = i;
            Snapshot.BotInfo b = act.snap.bots.get(i);
            TextView row = Ui.button(act, b.name == null || b.name.isEmpty() ? "(unnamed)" : b.name, !curGlobal && i == act.selected, false);
            row.setGravity(Gravity.START | Gravity.CENTER_VERTICAL);
            LinearLayout.LayoutParams rlp = Ui.matchWidth();
            rlp.bottomMargin = Ui.dp(5);
            row.setOnClickListener(v -> {
                d.dismiss();
                globalMode = false;
                act.selectBot(idx);
                builtKey = "";
                refresh();
            });
            list.addView(row, rlp);
        }
    }

    @Override
    public void refresh() {
        if (host == null) return;
        String key = currentKey();
        if (!key.equals(builtKey)) {
            rebuild();
            return;
        }
        if (isGlobal()) {
            if (pickerLabel != null) pickerLabel.setText("Global (no bot)");
            if (luaStateView != null) {
                String st = act.snap.globalLuaStatus;
                luaStateView.setText("Lua: " + (st == null || st.isEmpty() || "Idle".equals(st) ? "Global" : st));
            }
            updateLogs();
            return;
        }
        int idx = act.selectedBot();
        if (idx < 0 || idx >= act.snap.bots.size()) return;
        Snapshot.BotInfo b = act.snap.bots.get(idx);
        if (pickerLabel != null) pickerLabel.setText(b.name == null || b.name.isEmpty() ? "(unnamed)" : b.name);
        if (luaStateView != null) luaStateView.setText("Lua: " + b.luaStatus);
        updateLogs();
    }
}
