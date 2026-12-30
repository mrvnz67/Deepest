package com.deepest.app;

import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
import android.widget.CheckBox;
import android.widget.EditText;
import android.widget.FrameLayout;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;

import org.json.JSONObject;

import java.util.ArrayList;
import java.util.Iterator;
import java.util.LinkedHashSet;
import java.util.List;
import java.util.Locale;
import java.util.Set;

public class BotsScreen implements TabScreen {
    private final MainActivity act;
    private final ProfileScreen profile;
    private static final String[] SUB_TABS = {"Profil", "World", "Inventory", "Automation", "Logs"};
    private static int subTab = 0;
    private final TextView[] subBtns = new TextView[SUB_TABS.length];
    private final View[] subViews = new View[SUB_TABS.length];
    private FrameLayout subContent;
    private AutomationScreen automationPanel;
    private WorldView worldPanel;
    private InventoryScreen inventoryPanel;
    private LogsScreen logsPanel;

    private EditText searchInput;
    private CheckBox selectAll;
    private TextView removeBtn;
    private TextView countView;
    private LinearLayout listBox;
    private ScrollView listScroll;

    private String filter = "";
    private boolean multi = false;
    private boolean syncingSelectAll = false;
    private final Set<Integer> checked = new LinkedHashSet<>();
    private String listSig = "";

    public BotsScreen(MainActivity act) {
        this.act = act;
        this.profile = new ProfileScreen(act);
    }

    @Override
    public View build() {
        LinearLayout root = Ui.col(act);
        root.setBackgroundColor(Ui.BG);
        root.setPadding(Ui.dp(12), Ui.dp(12), Ui.dp(12), Ui.dp(12));

        LinearLayout content = Ui.row(act);
        content.setGravity(Gravity.TOP);

        int sidebarDp = Math.max(190, Math.min(300, Math.round(Ui.widthDp() * 0.27f)));
        LinearLayout side = Ui.col(act);
        side.setBackground(Ui.shape(Ui.PANEL, 12f, Ui.BORDER, 1f));
        side.setPadding(Ui.dp(12), Ui.dp(12), Ui.dp(12), Ui.dp(12));
        side.setLayoutParams(new LinearLayout.LayoutParams(Ui.dp(sidebarDp), ViewGroup.LayoutParams.MATCH_PARENT));

        LinearLayout sideHead = Ui.row(act);
        TextView sideTitle = Ui.bold(act, "Bots", Ui.MUTED, 11f);
        sideHead.addView(sideTitle, Ui.lp(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f));
        countView = Ui.text(act, "", 10.5f, Ui.MUTED, false);
        countView.setTypeface(android.graphics.Typeface.MONOSPACE);
        sideHead.addView(countView);
        side.addView(sideHead, Ui.matchWidth());

        searchInput = Ui.input(act, "Search bots");
        searchInput.setTextSize(12f);
        searchInput.addTextChangedListener(new android.text.TextWatcher() {
            @Override public void beforeTextChanged(CharSequence s, int start, int count, int after) {}
            @Override public void onTextChanged(CharSequence s, int start, int before, int count) {}
            @Override public void afterTextChanged(android.text.Editable s) {
                filter = s.toString().trim().toLowerCase(Locale.US);
                refreshListNow();
            }
        });
        LinearLayout.LayoutParams slp = Ui.matchWidth();
        slp.topMargin = Ui.dp(8);
        side.addView(searchInput, slp);

        LinearLayout row1 = Ui.row(act);
        LinearLayout.LayoutParams r1lp = Ui.matchWidth();
        r1lp.topMargin = Ui.dp(8);
        TextView loadBtn = Ui.button(act, "Load", false, false);
        loadBtn.setTextSize(11.5f);
        loadBtn.setOnClickListener(v -> loadBots());
        row1.addView(loadBtn, Ui.lp(0, Ui.dp(32), 1f));
        TextView saveBtn = Ui.button(act, "Save", false, false);
        saveBtn.setTextSize(11.5f);
        LinearLayout.LayoutParams svlp = Ui.lp(0, Ui.dp(32), 1f);
        svlp.leftMargin = Ui.dp(8);
        saveBtn.setOnClickListener(v -> saveBots());
        row1.addView(saveBtn, svlp);
        side.addView(row1, r1lp);

        LinearLayout row2 = Ui.row(act);
        LinearLayout.LayoutParams r2lp = Ui.matchWidth();
        r2lp.topMargin = Ui.dp(8);
        TextView addBtn = Ui.button(act, "+ Add Bot", true, false);
        addBtn.setTextSize(11.5f);
        addBtn.setOnClickListener(v -> BotAddDialog.show(act, () -> {
            listSig = "";
            refreshListNow();
        }));
        row2.addView(addBtn, Ui.lp(0, Ui.dp(32), 1f));
        removeBtn = Ui.button(act, "Remove", false, true);
        removeBtn.setTextSize(11.5f);
        LinearLayout.LayoutParams rmlp = Ui.lp(0, Ui.dp(32), 1f);
        rmlp.leftMargin = Ui.dp(8);
        removeBtn.setOnClickListener(v -> removeSelected());
        row2.addView(removeBtn, rmlp);
        side.addView(row2, r2lp);

        LinearLayout selectRow = Ui.row(act);
        LinearLayout.LayoutParams selLp = Ui.matchWidth();
        selLp.topMargin = Ui.dp(8);
        selectAll = new CheckBox(act);
        selectAll.setText("Select all");
        selectAll.setTextColor(Ui.TEXT_SECONDARY);
        selectAll.setTextSize(12f);
        selectAll.setButtonTintList(android.content.res.ColorStateList.valueOf(Ui.ACCENT_SOFT));
        selectAll.setOnCheckedChangeListener((b, v) -> {
            if (syncingSelectAll) return;
            multi = v;
            checked.clear();
            if (v) {
                for (int i = 0; i < act.snap.bots.size(); ++i) checked.add(i);
            }
            refreshListNow();
            refreshRemoveLabel();
            if (v) act.applyAutomationToSyncTargets(act.selectedBot());
        });
        selectRow.addView(selectAll, Ui.lp(ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT));
        side.addView(selectRow, selLp);

        View divider = Ui.divider(act);
        LinearLayout.LayoutParams dlp = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, Math.max(1, Ui.dp(1)));
        dlp.topMargin = Ui.dp(8);
        side.addView(divider, dlp);

        listScroll = new ScrollView(act);
        listScroll.setVerticalScrollBarEnabled(false);
        listBox = Ui.col(act);
        listBox.setPadding(0, Ui.dp(8), 0, Ui.dp(4));
        listScroll.addView(listBox, new ScrollView.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT));
        side.addView(listScroll, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, 0, 1f));

        content.addView(side);

        FrameLayout right = new FrameLayout(act);
        LinearLayout.LayoutParams rightLp = Ui.lp(0, ViewGroup.LayoutParams.MATCH_PARENT, 1f);
        rightLp.leftMargin = Ui.dp(12);
        right.setBackground(Ui.shape(Ui.PANEL2, 12f, Ui.BORDER, 1f));

        LinearLayout rightCol = Ui.col(act);
        LinearLayout subnav = Ui.row(act);
        subnav.setBackgroundColor(Ui.PANEL);
        subnav.setPadding(Ui.dp(8), Ui.dp(8), Ui.dp(8), Ui.dp(8));
        for (int i = 0; i < SUB_TABS.length; ++i) {
            final int si = i;
            TextView b = Ui.text(act, SUB_TABS[i], 12f, Ui.TEXT_SECONDARY, true);
            b.setGravity(Gravity.CENTER);
            b.setPadding(Ui.dp(8), Ui.dp(6), Ui.dp(8), Ui.dp(6));
            b.setClickable(true);
            b.setFocusable(true);
            b.setOnClickListener(v -> showSubTab(si));
            LinearLayout.LayoutParams blp = Ui.lp(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f);
            if (i > 0) blp.leftMargin = Ui.dp(4);
            subnav.addView(b, blp);
            subBtns[i] = b;
        }
        rightCol.addView(subnav, Ui.matchWidth());

        subContent = new FrameLayout(act);
        rightCol.addView(subContent, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, 0, 1f));

        subViews[0] = profile.build();
        worldPanel = new WorldView(act);
        subViews[1] = worldPanel;
        inventoryPanel = new InventoryScreen(act);
        subViews[2] = inventoryPanel;
        automationPanel = new AutomationScreen(act);
        subViews[3] = automationPanel.build();
        logsPanel = new LogsScreen(act);
        subViews[4] = logsPanel;

        right.addView(rightCol, new FrameLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT));
        content.addView(right, rightLp);

        showSubTab(subTab);

        root.addView(content, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, 0, 1f));
        listSig = "";
        updateCount(0);
        return root;
    }

    private void showSubTab(int idx) {
        if (idx < 0 || idx >= SUB_TABS.length) idx = 0;
        subTab = idx;
        for (int i = 0; i < subBtns.length; ++i) {
            if (subBtns[i] == null) continue;
            boolean on = i == idx;
            subBtns[i].setTextColor(on ? Ui.TEXT : Ui.TEXT_SECONDARY);
            if (on) subBtns[i].setBackground(Ui.shape(Ui.HOVER, 8f, Ui.BORDER_SOFT, 1f));
            else subBtns[i].setBackgroundColor(0x00000000);
        }
        if (subContent != null) {
            subContent.removeAllViews();
            View v = subViews[idx];
            if (v != null) {
                if (v.getParent() instanceof ViewGroup) ((ViewGroup) v.getParent()).removeView(v);
                subContent.addView(v, new FrameLayout.LayoutParams(
                        ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT));
            }
        }
        refreshSubTab();
    }

    private void refreshSubTab() {
        switch (subTab) {
            case 0: profile.refresh(); break;
            case 1: if (worldPanel != null) worldPanel.refresh(); break;
            case 2: if (inventoryPanel != null) inventoryPanel.refresh(); break;
            case 3: if (automationPanel != null) automationPanel.refresh(); break;
            case 4: if (logsPanel != null) logsPanel.refresh(); break;
            default: break;
        }
    }

    private String buildListSig() {
        StringBuilder sb = new StringBuilder();
        sb.append(filter).append('|').append(multi).append('|').append(act.selected).append('|');
        for (Integer c : checked) sb.append(c).append(',');
        sb.append(';');
        for (Snapshot.BotInfo b : act.snap.bots) {
            sb.append(b.id).append('|').append(b.name).append('|').append(b.loginMode).append('|')
                    .append(b.status).append('|').append(b.running).append('|').append(b.world).append('|')
                    .append(b.luaRunning).append(';');
        }
        return sb.toString();
    }

    private void refreshListNow() {
        listSig = buildListSig();
        rebuildList();
        refreshRemoveLabel();
    }

    private void rebuildList() {
        if (listBox == null) return;
        listBox.removeAllViews();
        syncingSelectAll = true;
        selectAll.setChecked(multi);
        syncingSelectAll = false;

        int shown = 0;
        int total = act.snap.bots.size();
        for (int i = 0; i < total; ++i) {
            final int idx = i;
            Snapshot.BotInfo b = act.snap.bots.get(i);
            String name = b.name == null || b.name.isEmpty() ? "(unnamed)" : b.name;
            if (!filter.isEmpty()) {
                String hay = (name + " " + b.modeLabel() + " " + b.world + " " + b.status + " " + b.id)
                        .toLowerCase(Locale.US);
                if (!hay.contains(filter)) continue;
            }
            boolean selected = act.selected == i;
            boolean isChecked = multi && checked.contains(i);
            LinearLayout row = Ui.row(act);
            row.setPadding(Ui.dp(8), Ui.dp(7), Ui.dp(8), Ui.dp(7));
            row.setClickable(true);
            boolean active = isChecked || selected;
            row.setBackground(active ? Ui.shape(Ui.ROW_ACTIVE, 8f, Ui.BORDER_SOFT, 1f) : null);
            if (multi) {
                final CheckBox cb = new CheckBox(act);
                cb.setChecked(isChecked);
                cb.setButtonTintList(android.content.res.ColorStateList.valueOf(Ui.ACCENT_SOFT));
                cb.setPadding(0, 0, 0, 0);
                cb.setMinimumWidth(0);
                cb.setMinimumHeight(0);
                cb.setOnCheckedChangeListener((view, v) -> {
                    if (v) checked.add(idx);
                    else checked.remove(idx);
                    refreshListNow();
                });
                LinearLayout.LayoutParams cblp = Ui.lp(ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT);
                cblp.rightMargin = Ui.dp(2);
                row.addView(cb, cblp);
            }
            LinearLayout textCol = Ui.col(act);
            TextView nameView = Ui.text(act, name, 12f, Ui.TABLE_TEXT, active);
            Ui.singleLine(nameView);
            textCol.addView(nameView);
            String state = b.running ? (b.inWorld ? "in world" : "connecting") : (b.luaRunning ? "lua" : "idle");
            String sub = b.modeLabel() + " \u00b7 " + state + (b.world == null || b.world.isEmpty() ? "" : " \u00b7 " + b.world);
            TextView subView = Ui.text(act, sub, 10.5f, b.running ? (b.inWorld ? Ui.SUCCESS : Ui.WARN) : Ui.TABLE_TEXT2, false);
            Ui.singleLine(subView);
            textCol.addView(subView);
            row.addView(textCol, Ui.lp(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f));
            row.setOnClickListener(v -> {
                if (multi) {
                    act.selected = idx;
                    refreshListNow();
                    act.applyAutomationToSyncTargets(idx);
                } else {
                    act.selectBot(idx);
                }
                refreshListNow();
                profile.refresh();
                if (subTab != 0) refreshSubTab();
            });
            listBox.addView(row, Ui.matchWidth());
            if (shown > 0) { /* keep simple */ }
            ++shown;
        }
        if (shown == 0) {
            TextView empty = Ui.hint(act, total == 0 ? "No bots yet. Click + Add Bot." : "No bots match the search.");
            empty.setTextColor(Ui.TABLE_TEXT2);
            empty.setPadding(Ui.dp(4), Ui.dp(8), Ui.dp(4), Ui.dp(8));
            listBox.addView(empty, Ui.matchWidth());
        }
        updateCount(shown);
        syncAutomationTargets();
    }

    private void syncAutomationTargets() {
        if (!multi || checked.isEmpty()) {
            act.automationSyncTargets = java.util.Collections.emptySet();
            return;
        }
        Set<Integer> targets = new LinkedHashSet<>();
        for (Integer c : checked) {
            if (c != null && c >= 0 && c < act.snap.bots.size()) targets.add(c);
        }
        act.automationSyncTargets = targets;
    }

    private void updateCount(int shown) {
        if (countView == null) return;
        int total = act.snap.bots.size();
        if (filter.isEmpty()) countView.setText(total + (total == 1 ? " bot" : " bots"));
        else countView.setText(shown + "/" + total);
    }

    private void refreshRemoveLabel() {
        if (removeBtn == null) return;
        if (multi && !checked.isEmpty()) removeBtn.setText("Remove (" + checked.size() + ")");
        else removeBtn.setText("Remove");
    }

    private void removeSelected() {
        if (multi) {
            List<Integer> targets = new ArrayList<>();
            for (Integer c : checked) {
                if (c >= 0 && c < act.snap.bots.size()) targets.add(c);
            }
            if (targets.isEmpty()) {
                act.toast("Select bots to remove first");
                return;
            }
            java.util.Collections.sort(targets, java.util.Collections.reverseOrder());
            for (int idx : targets) NativeBridge.removeBot(idx);
            int removed = targets.size();
            checked.clear();
            multi = false;
            act.automationSyncTargets = java.util.Collections.emptySet();
            act.reload();
            listSig = "";
            refreshListNow();
            profile.refresh();
            act.toast("Removed " + removed + " bot(s)");
            return;
        }
        int idx = act.selectedBot();
        if (idx < 0) {
            act.toast("Select a bot first");
            return;
        }
        NativeBridge.removeBot(idx);
        act.reload();
        listSig = "";
        refreshListNow();
        profile.refresh();
        act.toast("Bot removed");
    }

    private void saveBots() {
        String json = NativeBridge.saveBots();
        try {
            JSONObject o = new JSONObject(json == null ? "{}" : json);
            boolean ok = o.optBoolean("ok", false);
            String err = o.optString("error", "");
            act.toast(ok ? "Saved to bot.json" : "Save failed: " + err);
        } catch (Exception e) {
            act.toast("Save failed");
        }
    }

    private void loadBots() {
        String json = NativeBridge.loadBots();
        int loaded = 0;
        String err = "";
        try {
            JSONObject o = new JSONObject(json == null ? "{}" : json);
            loaded = o.optInt("loaded", 0);
            err = o.optString("error", "");
        } catch (Exception e) {
            err = "invalid response";
        }
        if (loaded > 0) {
            act.reload();
            act.selected = act.snap.bots.isEmpty() ? -1 : act.snap.bots.size() - 1;
            listSig = "";
            refreshListNow();
            profile.refresh();
            act.toast("Loaded " + loaded + " bot(s) from bot.json");
        } else {
            act.toast("Load failed: " + (err.isEmpty() ? "no new bot loaded" : err));
        }
    }

    @Override
    public void refresh() {
        if (listBox == null) return;
        if (!multi && !checked.isEmpty()) checked.clear();
        Iterator<Integer> it = checked.iterator();
        while (it.hasNext()) {
            int c = it.next();
            if (c < 0 || c >= act.snap.bots.size()) it.remove();
        }
        String sig = buildListSig();
        if (!sig.equals(listSig)) {
            listSig = sig;
            rebuildList();
            refreshRemoveLabel();
        }
        profile.refresh();
        if (subTab != 0) refreshSubTab();
    }
}
