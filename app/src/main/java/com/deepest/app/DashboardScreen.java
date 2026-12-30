package com.deepest.app;

import android.view.View;
import android.view.ViewGroup;
import android.widget.CheckBox;
import android.widget.HorizontalScrollView;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;

import java.util.HashSet;
import java.util.Set;

public class DashboardScreen implements TabScreen {
    private static final float GAP = 10f;
    private static final float W_CHK = 32f, W_GROWID = 140f, W_LEVEL = 48f, W_PLAY = 76f, W_MODE = 68f,
            W_WORLD = 96f, W_POS = 72f, W_GEMS = 56f, W_PING = 64f, W_MALADY = 68f;
    private static final float TABLE_W = 16f + W_CHK + W_GROWID + W_LEVEL + W_PLAY + W_MODE
            + W_WORLD + W_POS + W_GEMS + W_PING + W_MALADY + GAP * 9f;

    private final MainActivity act;
    private LinearLayout rowsBox;
    private float growIdW = W_GROWID;
    private float tableWidthDp = TABLE_W;
    private String rowsSig = "";
    private TextView statBots, statRun, statWorld, statLua;
    private final Set<Long> selectedIds = new HashSet<>();
    private boolean hiddenGrowId = false;
    private CheckBox selectAllBox;
    private boolean updatingSelectAll = false;

    public DashboardScreen(MainActivity act) {
        this.act = act;
    }

    @Override
    public View build() {
        ScrollView sv = new ScrollView(act);
        sv.setFillViewport(true);
        sv.setVerticalScrollBarEnabled(false);
        sv.setBackgroundColor(Ui.BG);
        float availTableDp = Math.max(320f, Ui.contentDp() - 48f);
        float extra = Math.max(0f, availTableDp - TABLE_W);
        growIdW = W_GROWID + extra;
        tableWidthDp = TABLE_W + extra;
        LinearLayout root = Ui.col(act);
        root.setPadding(Ui.dp(12), Ui.dp(12), Ui.dp(12), Ui.dp(12));

        LinearLayout overview = Ui.card(act);
        LinearLayout stats = Ui.row(act);
        stats.setGravity(android.view.Gravity.CENTER_VERTICAL);
        statBots = statCell(stats, "Bots", false);
        statRun = statCell(stats, "Running", true);
        statWorld = statCell(stats, "In world", true);
        statLua = statCell(stats, "Lua active", true);
        overview.addView(stats, Ui.matchWidth());
        LinearLayout.LayoutParams olp = Ui.matchWidth();
        olp.bottomMargin = Ui.dp(12);
        root.addView(overview, olp);

        LinearLayout tableCard = Ui.card(act);
        LinearLayout tools = Ui.row(act);
        tools.setGravity(android.view.Gravity.CENTER_VERTICAL);
        selectAllBox = new CheckBox(act);
        selectAllBox.setText("Select all");
        selectAllBox.setTextColor(Ui.TABLE_TEXT2);
        selectAllBox.setTextSize(11.5f);
        selectAllBox.setButtonTintList(android.content.res.ColorStateList.valueOf(Ui.ACCENT));
        selectAllBox.setPadding(0, 0, 0, 0);
        selectAllBox.setOnCheckedChangeListener((b, v) -> {
            if (updatingSelectAll) return;
            selectedIds.clear();
            if (v) for (Snapshot.BotInfo bot : act.snap.bots) selectedIds.add(bot.id);
            rebuildRows();
        });
        tools.addView(selectAllBox, Ui.lp(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f));

        CheckBox hiddenBox = new CheckBox(act);
        hiddenBox.setText("Hidden");
        hiddenBox.setTextColor(Ui.TABLE_TEXT2);
        hiddenBox.setTextSize(11.5f);
        hiddenBox.setButtonTintList(android.content.res.ColorStateList.valueOf(Ui.ACCENT));
        hiddenBox.setPadding(0, 0, 0, 0);
        hiddenBox.setChecked(hiddenGrowId);
        hiddenBox.setOnCheckedChangeListener((b, v) -> {
            hiddenGrowId = v;
            rebuildRows();
        });
        tools.addView(hiddenBox, Ui.lp(ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT));
        LinearLayout.LayoutParams tlp = Ui.matchWidth();
        tlp.bottomMargin = Ui.dp(8);
        tableCard.addView(tools, tlp);

        HorizontalScrollView tableScroll = new HorizontalScrollView(act);
        tableScroll.setHorizontalScrollBarEnabled(true);
        tableScroll.setFillViewport(true);
        LinearLayout tableBody = Ui.col(act);
        tableBody.addView(buildHeader(), Ui.lp(Ui.dp(tableWidthDp), ViewGroup.LayoutParams.WRAP_CONTENT));
        tableBody.addView(Ui.divider(act));
        rowsBox = Ui.col(act);
        tableBody.addView(rowsBox, Ui.lp(Ui.dp(tableWidthDp), ViewGroup.LayoutParams.WRAP_CONTENT));
        tableScroll.addView(tableBody, new HorizontalScrollView.LayoutParams(
                ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT));
        tableCard.addView(tableScroll, Ui.matchWidth());
        root.addView(tableCard, Ui.matchWidth());

        sv.addView(root, new ScrollView.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT));
        updateStats();
        return sv;
    }

    private TextView statCell(LinearLayout row, String label, boolean divider) {
        if (divider) {
            View d = new View(act);
            d.setBackgroundColor(Ui.BORDER);
            LinearLayout.LayoutParams dlp = Ui.lp(Math.max(1, Ui.dp(1)), Ui.dp(28));
            dlp.leftMargin = Ui.dp(8);
            dlp.rightMargin = Ui.dp(8);
            row.addView(d, dlp);
        }
        LinearLayout box = Ui.col(act);
        TextView l = Ui.text(act, label, 10.5f, Ui.MUTED, false);
        TextView v = Ui.bold(act, "0", Ui.TEXT, 20f);
        v.setPadding(0, Ui.dp(2), 0, 0);
        box.addView(l);
        box.addView(v);
        LinearLayout.LayoutParams blp = Ui.lp(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f);
        row.addView(box, blp);
        return v;
    }

    private void updateStats() {
        if (statBots == null) return;
        statBots.setText(String.valueOf(act.snap.bots.size()));
        statRun.setText(String.valueOf(act.snap.runningCount()));
        statRun.setTextColor(act.snap.runningCount() > 0 ? Ui.SUCCESS : Ui.TEXT);
        statWorld.setText(String.valueOf(act.snap.inWorldCount()));
        statWorld.setTextColor(act.snap.inWorldCount() > 0 ? Ui.ACCENT_SOFT : Ui.TEXT);
        int lua = 0;
        for (Snapshot.BotInfo b : act.snap.bots) if (b.luaRunning) ++lua;
        statLua.setText(String.valueOf(lua));
        statLua.setTextColor(lua > 0 ? Ui.ACCENT_SOFT : Ui.TEXT);
    }

    private View buildHeader() {
        LinearLayout r = Ui.row(act);
        r.setGravity(android.view.Gravity.CENTER_VERTICAL);
        r.setPadding(Ui.dp(8), Ui.dp(6), Ui.dp(8), Ui.dp(6));
        r.addView(headCell(""), colLp(W_CHK, false));
        r.addView(headCell("GrowID"), colLp(growIdW, false));
        r.addView(headCell("Level"), colLp(W_LEVEL, false));
        r.addView(headCell("PlayTime"), colLp(W_PLAY, false));
        r.addView(headCell("Mode"), colLp(W_MODE, false));
        r.addView(headCell("World"), colLp(W_WORLD, false));
        r.addView(headCell("Position"), colLp(W_POS, false));
        r.addView(headCell("Gems"), colLp(W_GEMS, false));
        r.addView(headCell("Ping"), colLp(W_PING, false));
        r.addView(headCell("Malady"), colLp(W_MALADY, true));
        return r;
    }

    private TextView headCell(String text) {
        TextView t = Ui.text(act, text, 10.5f, Ui.TABLE_HEAD, true);
        t.setMaxLines(1);
        t.setEllipsize(android.text.TextUtils.TruncateAt.END);
        return t;
    }

    private LinearLayout.LayoutParams colLp(float widthDp, boolean last) {
        LinearLayout.LayoutParams lp = Ui.lp(Ui.dp(widthDp), ViewGroup.LayoutParams.WRAP_CONTENT);
        if (!last) lp.rightMargin = Ui.dp(GAP);
        return lp;
    }

    private TextView cell(String text, int color, float sp, boolean bold) {
        TextView t = Ui.text(act, text, sp, color, bold);
        t.setMaxLines(1);
        t.setEllipsize(android.text.TextUtils.TruncateAt.END);
        t.setPadding(0, Ui.dp(8), 0, Ui.dp(8));
        return t;
    }

    private String growIdLabel(Snapshot.BotInfo b) {
        if (hiddenGrowId) return "Hidden";
        if (b.growId != null && !b.growId.isEmpty()) return b.growId;
        if (b.username != null && !b.username.isEmpty()) return b.username;
        return b.name == null || b.name.isEmpty() ? "-" : b.name;
    }

    private String buildRowsSignature() {
        StringBuilder sb = new StringBuilder();
        sb.append(act.selected).append(';');
        sb.append(hiddenGrowId).append(';');
        for (Snapshot.BotInfo b : act.snap.bots) {
            sb.append(b.id).append('|').append(b.name).append('|').append(b.growId).append('|')
                    .append(b.username).append('|').append(b.level).append('|').append(b.playtime).append('|')
                    .append(b.loginMode).append('|').append(b.world).append('|').append(b.hasPos).append('|')
                    .append(b.tileX).append(',').append(b.tileY).append('|').append(b.gems).append('|')
                    .append(b.ping).append(';');
        }
        return sb.toString();
    }

    private void rebuildRows() {
        if (rowsBox == null) return;
        rowsBox.removeAllViews();
        if (act.snap.bots.isEmpty()) {
            selectedIds.clear();
            updateSelectAll(false);
            TextView empty = Ui.hint(act, "No bot accounts yet. Open the Bots tab to add a Google token, GrowID account, or custom token.");
            empty.setTextColor(Ui.TABLE_TEXT2);
            empty.setPadding(Ui.dp(4), Ui.dp(12), Ui.dp(4), Ui.dp(12));
            rowsBox.addView(empty);
            rowsSig = buildRowsSignature();
            return;
        }
        Set<Long> valid = new HashSet<>();
        for (Snapshot.BotInfo b : act.snap.bots) valid.add(b.id);
        selectedIds.retainAll(valid);
        for (int i = 0; i < act.snap.bots.size(); ++i) {
            final int idx = i;
            Snapshot.BotInfo b = act.snap.bots.get(i);
            boolean sel = act.selected == i;
            LinearLayout r = Ui.row(act);
            r.setGravity(android.view.Gravity.CENTER_VERTICAL);
            r.setPadding(Ui.dp(8), 0, Ui.dp(8), 0);
            r.setBackground(sel ? Ui.shape(Ui.ROW_ACTIVE, 8f, Ui.BORDER_SOFT, 1f)
                    : Ui.shape(Ui.INSET, 8f, Ui.BORDER, 1f));
            r.setClickable(true);
            r.setOnClickListener(v -> {
                act.selectBot(idx);
                refresh();
            });
            CheckBox cb = new CheckBox(act);
            cb.setPadding(0, 0, 0, 0);
            cb.setButtonTintList(android.content.res.ColorStateList.valueOf(Ui.ACCENT));
            cb.setChecked(selectedIds.contains(b.id));
            cb.setOnCheckedChangeListener((btn, v) -> {
                if (v) selectedIds.add(b.id);
                else selectedIds.remove(b.id);
                updateSelectAll(selectedIds.size() == act.snap.bots.size());
            });
            LinearLayout.LayoutParams cblp = colLp(W_CHK, false);
            cblp.rightMargin = Ui.dp(GAP);
            r.addView(cb, cblp);
            r.addView(cell(growIdLabel(b), Ui.TABLE_TEXT, 12f, sel), colLp(growIdW, false));
            r.addView(cell(b.level > 0 ? String.valueOf(b.level) : "-", Ui.TABLE_TEXT2, 11.5f, false), colLp(W_LEVEL, false));
            r.addView(cell(b.playtime == null || b.playtime.isEmpty() ? "-" : b.playtime, Ui.TABLE_TEXT2, 11.5f, false), colLp(W_PLAY, false));
            r.addView(cell(b.modeLabel(), Ui.TABLE_TEXT2, 11.5f, false), colLp(W_MODE, false));
            r.addView(cell(b.world == null || b.world.isEmpty() ? "-" : b.world, Ui.TABLE_TEXT, 11.5f, false), colLp(W_WORLD, false));
            r.addView(cell(b.hasPos ? b.tileX + ", " + b.tileY : "-", Ui.TABLE_TEXT2, 11.5f, false), colLp(W_POS, false));
            android.widget.TextView gemsCell = cell(String.valueOf(b.gems), Ui.TABLE_TEXT2, 11.5f, false);
            gemsCell.setTypeface(android.graphics.Typeface.MONOSPACE);
            r.addView(gemsCell, colLp(W_GEMS, false));
            android.widget.TextView pingCell = cell(b.ping > 0 ? b.ping + " ms" : "-", Ui.TABLE_TEXT2, 11.5f, false);
            pingCell.setTypeface(android.graphics.Typeface.MONOSPACE);
            r.addView(pingCell, colLp(W_PING, false));
            r.addView(cell("-", Ui.TABLE_TEXT2, 11.5f, false), colLp(W_MALADY, true));
            rowsBox.addView(r, Ui.lp(Ui.dp(tableWidthDp), ViewGroup.LayoutParams.WRAP_CONTENT));
            if (i + 1 < act.snap.bots.size()) rowsBox.addView(Ui.divider(act));
        }
        updateSelectAll(!act.snap.bots.isEmpty() && selectedIds.size() == act.snap.bots.size());
        rowsSig = buildRowsSignature();
    }

    private void updateSelectAll(boolean checked) {
        if (selectAllBox == null) return;
        updatingSelectAll = true;
        selectAllBox.setChecked(checked);
        updatingSelectAll = false;
    }

    @Override
    public void refresh() {
        updateStats();
        String sig = buildRowsSignature();
        if (!sig.equals(rowsSig)) {
            rowsSig = sig;
            rebuildRows();
        }
    }
}
