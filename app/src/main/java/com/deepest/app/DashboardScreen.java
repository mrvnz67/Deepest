package com.deepest.app;

import android.view.View;
import android.view.ViewGroup;
import android.widget.HorizontalScrollView;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;

public class DashboardScreen implements TabScreen {
    private static final float W_ACC = 160f, W_MODE = 62f, W_WORLD = 90f, W_GEMS = 52f, W_PING = 48f;

    private final MainActivity act;
    private LinearLayout rowsBox;
    private String rowsSig = "";

    public DashboardScreen(MainActivity act) {
        this.act = act;
    }

    @Override
    public View build() {
        ScrollView sv = new ScrollView(act);
        sv.setFillViewport(true);
        sv.setVerticalScrollBarEnabled(false);
        sv.setBackgroundColor(Ui.BG);
        LinearLayout root = Ui.col(act);
        root.setPadding(Ui.dp(10), Ui.dp(8), Ui.dp(10), Ui.dp(10));

        LinearLayout tableCard = Ui.card(act);
        HorizontalScrollView tableScroll = new HorizontalScrollView(act);
        tableScroll.setHorizontalScrollBarEnabled(false);
        tableScroll.setFillViewport(true);
        LinearLayout tableBody = Ui.col(act);
        tableBody.addView(buildHeader(), Ui.matchWidth());
        tableBody.addView(Ui.divider(act));
        rowsBox = Ui.col(act);
        tableBody.addView(rowsBox, Ui.matchWidth());
        tableScroll.addView(tableBody, new HorizontalScrollView.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT));
        tableCard.addView(tableScroll, Ui.matchWidth());
        root.addView(tableCard, Ui.matchWidth());

        sv.addView(root, new ScrollView.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT));
        return sv;
    }

    private View buildHeader() {
        LinearLayout r = Ui.row(act);
        r.setPadding(0, Ui.dp(4), 0, Ui.dp(4));
        r.addView(headCell("Account"), colLp(0, 1f));
        r.addView(headCell("Mode"), colLp(Ui.dp(W_MODE), 0f));
        r.addView(headCell("World"), colLp(Ui.dp(W_WORLD), 0f));
        r.addView(headCell("Gems"), colLp(Ui.dp(W_GEMS), 0f));
        r.addView(headCell("Ping"), colLp(Ui.dp(W_PING), 0f));
        return r;
    }

    private TextView headCell(String text) {
        TextView t = Ui.text(act, text.toUpperCase(), 9.5f, Ui.MUTED, true);
        t.setLetterSpacing(0.06f);
        t.setMaxLines(1);
        t.setEllipsize(android.text.TextUtils.TruncateAt.END);
        return t;
    }

    private LinearLayout.LayoutParams colLp(int widthPx, float weight) {
        LinearLayout.LayoutParams lp = Ui.lp(widthPx, ViewGroup.LayoutParams.WRAP_CONTENT, weight);
        if (weight > 0f) lp.rightMargin = Ui.dp(6);
        return lp;
    }

    private TextView cell(String text, int color, float sp, boolean bold) {
        TextView t = Ui.text(act, text, sp, color, bold);
        t.setMaxLines(1);
        t.setEllipsize(android.text.TextUtils.TruncateAt.END);
        t.setPadding(0, Ui.dp(7), 0, Ui.dp(7));
        return t;
    }

    private String buildRowsSignature() {
        StringBuilder sb = new StringBuilder();
        sb.append(act.selected).append(';');
        for (Snapshot.BotInfo b : act.snap.bots) {
            sb.append(b.id).append('|').append(b.name).append('|').append(b.loginMode).append('|')
                    .append(b.world).append('|').append(b.gems).append('|').append(b.ping).append(';');
        }
        return sb.toString();
    }

    private void rebuildRows() {
        if (rowsBox == null) return;
        rowsBox.removeAllViews();
        if (act.snap.bots.isEmpty()) {
            TextView empty = Ui.hint(act, "No bot accounts yet. Open the Bots tab to add a Google token, GrowID account, or custom token.");
            empty.setPadding(Ui.dp(4), Ui.dp(12), Ui.dp(4), Ui.dp(12));
            rowsBox.addView(empty);
            return;
        }
        for (int i = 0; i < act.snap.bots.size(); ++i) {
            final int idx = i;
            Snapshot.BotInfo b = act.snap.bots.get(i);
            boolean sel = act.selected == i;
            LinearLayout r = Ui.row(act);
            r.setPadding(Ui.dp(4), 0, Ui.dp(4), 0);
            r.setBackgroundColor(sel ? Ui.ROW_ACTIVE : 0x00000000);
            r.setClickable(true);
            r.setOnClickListener(v -> {
                act.selectBot(idx);
                refresh();
            });
            String name = b.name == null || b.name.isEmpty() ? "(unnamed)" : b.name;
            r.addView(cell(name, sel ? Ui.ACCENT_SOFT : Ui.TEXT, 12.5f, sel), colLp(0, 1f));
            r.addView(cell(b.modeLabel(), Ui.TEXT_SECONDARY, 11.5f, false), colLp(Ui.dp(W_MODE), 0f));
            r.addView(cell(b.world == null || b.world.isEmpty() ? "-" : b.world, Ui.TEXT, 11.5f, false), colLp(Ui.dp(W_WORLD), 0f));
            r.addView(cell(String.valueOf(b.gems), Ui.TEXT, 11.5f, false), colLp(Ui.dp(W_GEMS), 0f));
            r.addView(cell(String.valueOf(b.ping), Ui.TEXT, 11.5f, false), colLp(Ui.dp(W_PING), 0f));
            rowsBox.addView(r, Ui.matchWidth());
            if (i + 1 < act.snap.bots.size()) rowsBox.addView(Ui.divider(act));
        }
    }

    @Override
    public void refresh() {
        String sig = buildRowsSignature();
        if (!sig.equals(rowsSig)) {
            rowsSig = sig;
            rebuildRows();
        }
    }
}
