package com.deepest.app;

import android.app.AlertDialog;
import android.graphics.Typeface;
import android.text.Editable;
import android.text.InputType;
import android.text.TextWatcher;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
import android.widget.CheckBox;
import android.widget.EditText;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;

public class LuaScreen implements TabScreen {
    private final MainActivity act;
    private static boolean selectAllBots = false;
    private static int moduleTab = 0;

    private LinearLayout host;
    private TextView pickerLabel;
    private EditText editor;
    private TextView metaView;
    private TextView statusView;
    private TextView luaStateView;
    private String builtKey = "";
    private String statusMsg = "";
    private boolean syncingScript = false;

    public LuaScreen(MainActivity act) {
        this.act = act;
    }

    private String currentKey() {
        int idx = act.selectedBot();
        if (idx < 0) return "empty";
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
        int idx = act.selectedBot();
        if (idx < 0) {
            TextView hint = Ui.hint(act, "Add or select a bot first. Lua scripts are stored per bot account.");
            hint.setPadding(0, Ui.dp(8), 0, 0);
            host.addView(hint);
            editor = null;
            return;
        }
        Snapshot.BotInfo b = act.snap.bots.get(idx);
        builtKey = currentKey();

        LinearLayout infoRow = Ui.row(act);
        infoRow.setPadding(0, Ui.dp(6), 0, Ui.dp(4));
        infoRow.addView(Ui.bold(act, b.name == null || b.name.isEmpty() ? "(unnamed)" : b.name, Ui.TEXT, 12.5f));
        metaView = Ui.text(act, "", 11f, Ui.MUTED, false);
        metaView.setTypeface(Typeface.MONOSPACE);
        LinearLayout.LayoutParams mlp = Ui.lp(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f);
        mlp.leftMargin = Ui.dp(10);
        infoRow.addView(metaView, mlp);
        luaStateView = Ui.bold(act, "Lua: " + b.luaStatus, Ui.ACCENT_SOFT, 11.5f);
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
        String script = b.luaScript;
        if (script == null || script.isEmpty()) {
            script = "-- Lua script for " + (b.name == null ? "bot" : b.name) + "\nbot.log('hello from bot executor')\n";
        }
        syncingScript = true;
        editor.setText(script);
        syncingScript = false;
        editor.addTextChangedListener(new TextWatcher() {
            @Override public void beforeTextChanged(CharSequence s, int start, int count, int after) {}
            @Override public void onTextChanged(CharSequence s, int start, int before, int count) {}
            @Override public void afterTextChanged(Editable s) {
                updateMeta();
            }
        });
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
        updateMeta();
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
        if (selectAllBots) {
            int okCount = 0;
            for (int i = 0; i < act.snap.bots.size(); ++i) {
                NativeBridge.setBotLuaScript(i, script);
                if (NativeBridge.runBotLua(i, script)) ++okCount;
            }
            statusMsg = "Started Lua on " + okCount + "/" + act.snap.bots.size() + " bots.";
            if (okCount > 0) BotService.ensure(act);
        } else {
            int idx = act.selectedBot();
            if (idx < 0) return;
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
        for (int i = 0; i < act.snap.bots.size(); ++i) {
            final int idx = i;
            Snapshot.BotInfo b = act.snap.bots.get(i);
            TextView row = Ui.button(act, b.name == null || b.name.isEmpty() ? "(unnamed)" : b.name, i == act.selected, false);
            row.setGravity(Gravity.START | Gravity.CENTER_VERTICAL);
            LinearLayout.LayoutParams rlp = Ui.matchWidth();
            rlp.bottomMargin = Ui.dp(5);
            row.setOnClickListener(v -> {
                d.dismiss();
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
        if (act.selectedBot() < 0) {
            if (!builtKey.equals("empty")) {
                builtKey = "empty";
                rebuild();
            }
            return;
        }
        String key = currentKey();
        if (!key.equals(builtKey)) {
            rebuild();
            return;
        }
        int idx = act.selectedBot();
        Snapshot.BotInfo b = act.snap.bots.get(idx);
        if (pickerLabel != null) pickerLabel.setText(b.name == null || b.name.isEmpty() ? "(unnamed)" : b.name);
        if (luaStateView != null) luaStateView.setText("Lua: " + b.luaStatus);
    }
}
