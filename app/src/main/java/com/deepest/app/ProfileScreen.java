package com.deepest.app;

import android.graphics.Typeface;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
import android.widget.EditText;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;

public class ProfileScreen {
    private final MainActivity act;
    private ScrollView scroller;
    private LinearLayout host;
    private String builtKey = "";
    private AutomationConfig draft = new AutomationConfig();
    private AutomationConfig baseDraft = new AutomationConfig();

    private TextView headerStatus;
    private TextView errorView;
    private TextView infoStatus;
    private TextView infoGrowId;
    private TextView infoPos;
    private TextView infoWorld;
    private TextView infoGems;
    private TextView infoLevel;
    private TextView infoPlaytime;
    private EditText worldInput;
    private TextView speedLabel;
    private TextView logView;
    private String logSig = "";
    private float moveSpeed = 1.0f;
    private int localMoveDelay = 150;
    private boolean dynamicDelay = true;

    public ProfileScreen(MainActivity act) {
        this.act = act;
    }

    public View build() {
        scroller = new ScrollView(act);
        scroller.setFillViewport(true);
        scroller.setVerticalScrollBarEnabled(false);
        scroller.setBackgroundColor(Ui.BG);
        host = Ui.col(act);
        host.setPadding(Ui.dp(10), Ui.dp(8), Ui.dp(10), Ui.dp(10));
        scroller.addView(host, new ScrollView.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT,
                ViewGroup.LayoutParams.WRAP_CONTENT));
        builtKey = "";
        return scroller;
    }

    private String currentKey() {
        int idx = act.selectedBot();
        if (idx < 0) return "empty";
        Snapshot.BotInfo b = act.snap.bots.get(idx);
        return idx + "|" + b.id + "|" + b.name;
    }

    private void rebuild() {
        host.removeAllViews();
        logView = null;
        logSig = "";
        headerStatus = null;
        errorView = null;
        infoStatus = null;
        infoGrowId = null;
        infoPos = null;
        infoWorld = null;
        infoGems = null;
        infoLevel = null;
        infoPlaytime = null;
        worldInput = null;
        speedLabel = null;
        int idx = act.selectedBot();
        if (idx < 0) {
            builtKey = "empty";
            LinearLayout card = Ui.card(act);
            card.addView(Ui.hint(act, "No bot selected. Add a bot or pick one from the list on the left."));
            host.addView(card, Ui.matchWidth());
            return;
        }
        Snapshot.BotInfo b = act.snap.bots.get(idx);
        baseDraft = b.automation.copy();
        draft = b.automation.copy();
        builtKey = currentKey();

        LinearLayout head = Ui.row(act);
        TextView nameView = Ui.bold(act, b.name == null || b.name.isEmpty() ? "(unnamed)" : b.name,
                Ui.ACCENT_SOFT, 15f);
        Ui.singleLine(nameView);
        head.addView(nameView, Ui.lp(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f));
        headerStatus = Ui.chip(act, b.running ? "ACTIVE" : "IDLE",
                b.running ? Ui.SUCCESS : Ui.MUTED);
        headerStatus.setPadding(Ui.dp(7), Ui.dp(3), Ui.dp(7), Ui.dp(3));
        head.addView(headerStatus);
        host.addView(head, Ui.matchWidth());
        if (b.error != null && !b.error.isEmpty()) {
            errorView = Ui.text(act, "Last error: " + b.error, 11.5f, Ui.DANGER, false);
            errorView.setPadding(0, Ui.dp(3), 0, 0);
            host.addView(errorView, Ui.matchWidth());
        }
        host.addView(spaceY(6));

        boolean twoCol = Ui.widthDp() * 0.70f >= 520f;

        LinearLayout infoCard = buildInfoCard(b, idx);
        LinearLayout moveCard = buildMoveCard(idx);
        LinearLayout prefCard = buildPrefCard(idx);
        LinearLayout intervalsCard = buildIntervalsCard(idx);

        if (twoCol) {
            LinearLayout row1 = Ui.row(act);
            row1.setGravity(Gravity.TOP);
            row1.addView(infoCard, Ui.lp(0, ViewGroup.LayoutParams.MATCH_PARENT, 1f));
            LinearLayout.LayoutParams m1 = Ui.lp(0, ViewGroup.LayoutParams.MATCH_PARENT, 1f);
            m1.leftMargin = Ui.dp(8);
            row1.addView(moveCard, m1);
            host.addView(row1, Ui.matchWidth());
            host.addView(spaceY(6));

            LinearLayout row2 = Ui.row(act);
            row2.setGravity(Gravity.TOP);
            row2.addView(prefCard, Ui.lp(0, ViewGroup.LayoutParams.MATCH_PARENT, 1f));
            LinearLayout.LayoutParams m2 = Ui.lp(0, ViewGroup.LayoutParams.MATCH_PARENT, 1f);
            m2.leftMargin = Ui.dp(8);
            row2.addView(intervalsCard, m2);
            host.addView(row2, Ui.matchWidth());
        } else {
            host.addView(infoCard, Ui.matchWidth());
            host.addView(spaceY(6));
            host.addView(moveCard, Ui.matchWidth());
            host.addView(spaceY(6));
            host.addView(prefCard, Ui.matchWidth());
            host.addView(spaceY(6));
            host.addView(intervalsCard, Ui.matchWidth());
        }
        host.addView(spaceY(6));

        LinearLayout logCard = Ui.card(act);
        logCard.addView(panelHeader("Live Log"));
        if (b.logs.isEmpty()) {
            logCard.addView(Ui.hint(act, "No log entries yet."));
            logView = null;
        } else {
            logView = Ui.text(act, buildLogText(b), 10.5f, Ui.TEXT_SECONDARY, false);
            logView.setTypeface(Typeface.MONOSPACE);
            logView.setLineSpacing(Ui.dp(1.5f), 1f);
            logView.setTextIsSelectable(true);
            logCard.addView(logView, Ui.matchWidth());
            logSig = logSignature(b);
        }
        host.addView(logCard, Ui.matchWidth());
    }

    private String logSignature(Snapshot.BotInfo b) {
        int lastLog = b.logs.isEmpty() ? 0 : b.logs.get(b.logs.size() - 1).hashCode();
        return b.logs.size() + "|" + lastLog;
    }

    private String buildLogText(Snapshot.BotInfo b) {
        int from = Math.max(0, b.logs.size() - 40);
        StringBuilder sb = new StringBuilder();
        for (int i = from; i < b.logs.size(); ++i) {
            if (sb.length() > 0) sb.append('\n');
            sb.append(b.logs.get(i));
        }
        return sb.toString();
    }

    private View spaceY(int dp) {
        View v = new View(act);
        v.setLayoutParams(new LinearLayout.LayoutParams(1, Ui.dp(dp)));
        return v;
    }

    private LinearLayout.LayoutParams halfLp(int leftMargin) {
        LinearLayout.LayoutParams p = Ui.lp(0, Ui.dp(30), 1f);
        p.leftMargin = Ui.dp(leftMargin);
        return p;
    }

    private String text(EditText e) {
        return e == null ? "" : e.getText().toString().trim();
    }

    private View panelHeader(String title) {
        TextView t = Ui.bold(act, title.toUpperCase(), Ui.MUTED, 10f);
        t.setLetterSpacing(0.08f);
        t.setBackgroundColor(Ui.INSET);
        t.setPadding(Ui.dp(8), Ui.dp(4), Ui.dp(8), Ui.dp(4));
        LinearLayout.LayoutParams lp = Ui.matchWidth();
        lp.bottomMargin = Ui.dp(8);
        t.setLayoutParams(lp);
        return t;
    }

    private View kvRow(String key, View value) {
        LinearLayout r = Ui.row(act);
        r.setPadding(0, Ui.dp(2), 0, Ui.dp(2));
        TextView k = Ui.text(act, key, 11.5f, Ui.MUTED, false);
        r.addView(k, Ui.lp(Ui.dp(86), ViewGroup.LayoutParams.WRAP_CONTENT));
        if (value instanceof TextView) {
            ((TextView) value).setMaxLines(1);
            ((TextView) value).setEllipsize(android.text.TextUtils.TruncateAt.END);
        }
        r.addView(value, Ui.lp(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f));
        return r;
    }

    private String growIdLabel(Snapshot.BotInfo b) {
        if (b.growId != null && !b.growId.isEmpty()) return b.growId;
        if ("growid".equals(b.loginMode) && b.username != null && !b.username.isEmpty()) return b.username;
        return "-";
    }

    private String posLabel(Snapshot.BotInfo b) {
        if (!b.hasPos) return "-";
        return b.tileX + ", " + b.tileY;
    }

    private int statusColor(Snapshot.BotInfo b) {
        if (!b.running) return Ui.MUTED;
        if (!b.error.isEmpty() || b.status.contains("failed")) return Ui.DANGER;
        if (b.inWorld) return Ui.SUCCESS;
        return Ui.WARN;
    }

    private LinearLayout buildInfoCard(Snapshot.BotInfo b, int idx) {
        LinearLayout infoCard = Ui.card(act);
        infoCard.addView(panelHeader("Bot Information"));
        LinearLayout kv = Ui.col(act);
        kv.addView(kvRow("Status", infoStatus = Ui.text(act, b.status, 12f, statusColor(b), false)));
        kv.addView(kvRow("GrowID", infoGrowId = Ui.text(act, growIdLabel(b), 12f, Ui.TEXT, false)));
        kv.addView(kvRow("Position", infoPos = Ui.text(act, posLabel(b), 12f, Ui.TEXT, false)));
        kv.addView(kvRow("World", infoWorld = Ui.text(act, b.world.isEmpty() ? "-" : b.world, 12f, Ui.TEXT, false)));
        kv.addView(kvRow("Gems / Ping", infoGems = Ui.text(act, b.gems + "  |  " + b.ping + " ms", 12f, Ui.TEXT, false)));
        kv.addView(kvRow("Level", infoLevel = Ui.text(act,
                b.level > 0 ? String.valueOf(b.level) : "-", 12f, Ui.TEXT, false)));
        kv.addView(kvRow("Playtime", infoPlaytime = Ui.text(act,
                b.playtime == null || b.playtime.isEmpty() ? "-" : b.playtime, 12f, Ui.TEXT, false)));
        infoCard.addView(kv, Ui.matchWidth());
        infoCard.addView(spaceY(6));

        LinearLayout controls = Ui.col(act);
        worldInput = Ui.inputValue(act, "World name", b.targetWorld == null ? "" : b.targetWorld);
        controls.addView(worldInput, Ui.matchWidth());
        controls.addView(spaceY(6));
        LinearLayout cRow = Ui.row(act);
        TextView leave = Ui.button(act, "\u2190 Leave", false, false);
        leave.setOnClickListener(v -> act.warpBot(idx, "EXIT"));
        cRow.addView(leave, halfLp(0));
        TextView warp = Ui.button(act, "\u2708 Warp", true, false);
        warp.setOnClickListener(v -> act.warpBot(idx, text(worldInput)));
        cRow.addView(warp, halfLp(6));
        controls.addView(cRow, Ui.matchWidth());
        controls.addView(spaceY(5));
        LinearLayout cRow2 = Ui.row(act);
        TextView connect = Ui.button(act, "Connect", true, false);
        connect.setOnClickListener(v -> act.startBot(idx));
        cRow2.addView(connect, halfLp(0));
        TextView disconnect = Ui.button(act, "Disconnect", false, true);
        disconnect.setOnClickListener(v -> act.stopBot(idx));
        cRow2.addView(disconnect, halfLp(6));
        controls.addView(cRow2, Ui.matchWidth());
        infoCard.addView(controls, Ui.matchWidth());
        return infoCard;
    }

    private LinearLayout buildMoveCard(int idx) {
        LinearLayout card = Ui.card(act);
        card.addView(panelHeader("Movement"));
        LinearLayout grid = Ui.col(act);
        grid.setGravity(Gravity.CENTER_HORIZONTAL);
        int bs = 40;
        int gap = 6;
        grid.addView(moveRow(idx, "\u25B2", 0, -1, bs, gap));
        LinearLayout mid = Ui.row(act);
        mid.setGravity(Gravity.CENTER_HORIZONTAL);
        mid.addView(moveCell(moveButton(idx, "\u25C0", -1, 0), bs, gap));
        mid.addView(moveCell(interactButton(idx), bs, gap));
        mid.addView(moveCell(moveButton(idx, "\u25B6", 1, 0), bs, gap));
        grid.addView(mid);
        grid.addView(moveRow(idx, "\u25BC", 0, 1, bs, gap));
        card.addView(grid, Ui.matchWidth());
        card.addView(spaceY(6));
        speedLabel = Ui.bold(act, String.format(java.util.Locale.US, "%.1fx", moveSpeed), Ui.ACCENT_SOFT, 12f);
        LinearLayout speedRow = Ui.row(act);
        speedRow.addView(Ui.label(act, "Speed", Ui.TEXT_SECONDARY, 12f), Ui.lp(Ui.dp(48), ViewGroup.LayoutParams.WRAP_CONTENT));
        speedRow.addView(Ui.seekBar(act, 5, 30, Math.round(moveSpeed * 10f), v -> {
            moveSpeed = v / 10f;
            if (speedLabel != null) speedLabel.setText(String.format(java.util.Locale.US, "%.1fx", moveSpeed));
        }), Ui.lp(0, Ui.dp(28), 1f));
        speedLabel.setGravity(Gravity.END);
        speedRow.addView(speedLabel, Ui.lp(Ui.dp(48), ViewGroup.LayoutParams.WRAP_CONTENT));
        card.addView(speedRow, Ui.matchWidth());
        return card;
    }

    private View moveCell(View v, int bs, int gap) {
        LinearLayout.LayoutParams lp = Ui.lp(Ui.dp(bs), Ui.dp(bs));
        int m = Ui.dp(Math.max(1, gap / 2));
        lp.setMargins(m, m, m, m);
        v.setLayoutParams(lp);
        return v;
    }

    private View movePad(int bs, int gap) {
        return moveCell(new View(act), bs, gap);
    }

    private LinearLayout moveRow(int idx, String label, int dx, int dy, int bs, int gap) {
        LinearLayout r = Ui.row(act);
        r.setGravity(Gravity.CENTER_HORIZONTAL);
        r.addView(movePad(bs, gap));
        r.addView(moveCell(moveButton(idx, label, dx, dy), bs, gap));
        r.addView(movePad(bs, gap));
        return r;
    }

    private TextView moveButton(int idx, String label, int dx, int dy) {
        TextView b = Ui.button(act, label, false, false);
        b.setPadding(0, 0, 0, 0);
        b.setMinHeight(0);
        b.setMinWidth(0);
        b.setOnClickListener(v -> {
            NativeBridge.moveBot(idx, dx, dy);
            String log = dy < 0 ? "Move Up" : dy > 0 ? "Move Down" : dx < 0 ? "Move Left" : "Move Right";
            NativeBridge.logBot(idx, log);
        });
        return b;
    }

    private TextView interactButton(int idx) {
        TextView b = Ui.button(act, "\u25CE", true, false);
        b.setPadding(0, 0, 0, 0);
        b.setMinHeight(0);
        b.setMinWidth(0);
        b.setOnClickListener(v -> {
            NativeBridge.interactBot(idx);
            NativeBridge.logBot(idx, "Interact");
        });
        return b;
    }

    private void pushAutomation(int idx) {
        act.pushAutomationDiff(idx, baseDraft, draft);
        baseDraft = draft.copy();
    }

    private LinearLayout buildPrefCard(int idx) {
        LinearLayout card = Ui.card(act);
        card.addView(panelHeader("Preferences"));
        card.addView(Ui.toggleRow(act, "Auto Collect", draft.autoCollect, v -> {
            draft.autoCollect = v;
            pushAutomation(idx);
        }), Ui.matchWidth());
        card.addView(Ui.toggleRow(act, "Anti Ghost", draft.antiGhost, v -> {
            draft.antiGhost = v;
            pushAutomation(idx);
        }), Ui.matchWidth());
        card.addView(Ui.toggleRow(act, "Dynamic Delay", dynamicDelay, v -> dynamicDelay = v), Ui.matchWidth());

        LinearLayout autoDiscRow = Ui.row(act);
        autoDiscRow.addView(Ui.label(act, "Auto Disconnect", Ui.TEXT_SECONDARY, 13f),
                Ui.lp(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f));
        TextView gearBtn = Ui.button(act, "\u2699", false, false);
        gearBtn.setTextSize(12f);
        gearBtn.setPadding(0, 0, 0, 0);
        gearBtn.setMinWidth(0);
        gearBtn.setMinHeight(0);
        gearBtn.setOnClickListener(v -> showAutoDisconnectOptions(idx));
        LinearLayout.LayoutParams gearLp = Ui.lp(Ui.dp(28), Ui.dp(26));
        gearLp.rightMargin = Ui.dp(6);
        autoDiscRow.addView(gearBtn, gearLp);
        android.widget.Switch autoDiscSw = Ui.switchView(act, draft.autoDisconnect);
        autoDiscSw.setOnCheckedChangeListener((b, v) -> {
            draft.autoDisconnect = v;
            pushAutomation(idx);
        });
        autoDiscRow.addView(autoDiscSw, Ui.lp(ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT));
        card.addView(autoDiscRow, Ui.matchWidth());

        card.addView(Ui.toggleRow(act, "Auto Accept Access", draft.autoAcceptAccess, v -> {
            draft.autoAcceptAccess = v;
            pushAutomation(idx);
        }), Ui.matchWidth());
        card.addView(Ui.toggleRow(act, "Auto Leave", draft.autoLeave, v -> {
            draft.autoLeave = v;
            pushAutomation(idx);
        }), Ui.matchWidth());
        card.addView(Ui.toggleRow(act, "Auto Reconnect", draft.autoReconnect, v -> {
            draft.autoReconnect = v;
            pushAutomation(idx);
        }), Ui.matchWidth());
        return card;
    }

    private void showAutoDisconnectOptions(int idx) {
        LinearLayout content = Ui.col(act);
        content.setPadding(Ui.dp(16), Ui.dp(4), Ui.dp(16), Ui.dp(12));
        content.addView(Ui.hint(act, "Disconnect automatically when the selected condition happens."), Ui.matchWidth());
        content.addView(spaceY(6));
        content.addView(Ui.toggleRow(act, "When Mods", draft.autoDisconnectWhenMods, v -> {
            draft.autoDisconnectWhenMods = v;
            pushAutomation(idx);
        }), Ui.matchWidth());
        ScrollView sv = Ui.scroll(act, content);
        act.showDialog("Auto Disconnect", sv);
    }

    private LinearLayout buildIntervalsCard(int idx) {
        LinearLayout card = Ui.card(act);
        card.addView(panelHeader("Intervals"));
        LinearLayout grid = Ui.col(act);
        grid.addView(intervalRow(idx, "Move", null, localMoveDelay, 50, 2000, v -> localMoveDelay = v));
        grid.addView(intervalRow(idx, "Collect", "collect", draft.collectDelayMs, 50, 2000, null));
        grid.addView(intervalRow(idx, "Punch", "breakBlocks", draft.punchDelayMs, 200, 2000, null));
        grid.addView(intervalRow(idx, "Place", "put", draft.placeDelayMs, 200, 2000, null));
        card.addView(grid, Ui.matchWidth());
        return card;
    }

    private LinearLayout intervalRow(int idx, String name, String toggleKey, int value, int min, int max, Ui.IntSink localSink) {
        LinearLayout r = Ui.row(act);
        r.setPadding(0, Ui.dp(2), 0, Ui.dp(2));
        boolean enabled = true;
        if (toggleKey != null) {
            if ("collect".equals(toggleKey)) enabled = draft.collect;
            else if ("breakBlocks".equals(toggleKey)) enabled = draft.breakBlocks;
            else if ("put".equals(toggleKey)) enabled = draft.put;
        }
        android.widget.Switch sw = Ui.switchView(act, enabled);
        sw.setOnCheckedChangeListener((b, v) -> {
            if (toggleKey != null) {
                if ("collect".equals(toggleKey)) draft.collect = v;
                else if ("breakBlocks".equals(toggleKey)) draft.breakBlocks = v;
                else if ("put".equals(toggleKey)) draft.put = v;
                pushAutomation(idx);
            }
        });
        r.addView(sw, Ui.lp(Ui.dp(62), ViewGroup.LayoutParams.WRAP_CONTENT));
        r.addView(Ui.label(act, name, Ui.TEXT_SECONDARY, 12f), Ui.lp(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f));
        EditText field = Ui.numberInput(act, "", value);
        Ui.bindInt(field, v -> {
            int clamped = Math.max(min, Math.min(max, v));
            if (toggleKey == null) {
                if (localSink != null) localSink.set(clamped);
            } else {
                if ("collect".equals(toggleKey)) draft.collectDelayMs = clamped;
                else if ("breakBlocks".equals(toggleKey)) draft.punchDelayMs = clamped;
                else if ("put".equals(toggleKey)) draft.placeDelayMs = clamped;
                pushAutomation(idx);
            }
        });
        r.addView(field, Ui.lp(Ui.dp(62), Ui.dp(30)));
        return r;
    }

    public void refresh() {
        if (host == null) return;
        if (act.selectedBot() < 0) {
            if (!builtKey.equals("empty")) rebuild();
            return;
        }
        String key = currentKey();
        if (!key.equals(builtKey)) {
            rebuild();
            return;
        }
        int idx = act.selectedBot();
        Snapshot.BotInfo b = act.snap.bots.get(idx);
        String errText = b.error == null ? "" : b.error;
        if (errorView == null && !errText.isEmpty()) {
            rebuild();
            return;
        }
        if (logView == null && !b.logs.isEmpty()) {
            rebuild();
            return;
        }
        if (errorView != null) {
            if (errText.isEmpty()) {
                errorView.setVisibility(View.GONE);
            } else {
                errorView.setVisibility(View.VISIBLE);
                errorView.setText("Last error: " + errText);
            }
        }
        if (headerStatus != null) {
            headerStatus.setText(b.running ? "ACTIVE" : "IDLE");
            headerStatus.setTextColor(b.running ? Ui.SUCCESS : Ui.MUTED);
        }
        if (infoStatus != null) {
            infoStatus.setText(b.status == null || b.status.isEmpty() ? "-" : b.status);
            infoStatus.setTextColor(statusColor(b));
        }
        if (infoGrowId != null) infoGrowId.setText(growIdLabel(b));
        if (infoPos != null) infoPos.setText(posLabel(b));
        if (infoWorld != null) infoWorld.setText(b.world == null || b.world.isEmpty() ? "-" : b.world);
        if (infoGems != null) infoGems.setText(b.gems + "  |  " + b.ping + " ms");
        if (infoLevel != null) {
            infoLevel.setText(b.level > 0 ? String.valueOf(b.level) : "-");
        }
        if (infoPlaytime != null) {
            infoPlaytime.setText(b.playtime == null || b.playtime.isEmpty() ? "-" : b.playtime);
        }
        String sig = logSignature(b);
        if (!sig.equals(logSig)) {
            logSig = sig;
            if (logView != null) logView.setText(buildLogText(b));
        }
    }
}
