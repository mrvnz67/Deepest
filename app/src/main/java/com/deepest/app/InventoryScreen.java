package com.deepest.app;

import android.view.Gravity;
import android.view.ViewGroup;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;

import java.util.List;
import java.util.Locale;

public class InventoryScreen extends LinearLayout {
    private final MainActivity act;
    private final TextView subtitle;
    private final LinearLayout listBox;
    private final ScrollView scroller;
    private String sig = "";

    public InventoryScreen(MainActivity act) {
        super(act);
        this.act = act;
        setOrientation(VERTICAL);
        setBackgroundColor(Ui.PANEL2);
        setPadding(Ui.dp(12), Ui.dp(12), Ui.dp(12), Ui.dp(12));

        TextView title = Ui.bold(act, "Inventory", Ui.MUTED, 11f);
        addView(title, Ui.matchWidth());

        subtitle = Ui.text(act, "No items", 11f, Ui.MUTED, false);
        LinearLayout.LayoutParams slp = Ui.matchWidth();
        slp.topMargin = Ui.dp(4);
        slp.bottomMargin = Ui.dp(8);
        addView(subtitle, slp);

        scroller = new ScrollView(act);
        scroller.setVerticalScrollBarEnabled(false);
        listBox = Ui.col(act);
        scroller.addView(listBox, new ScrollView.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT));
        addView(scroller, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, 0, 1f));
    }

    public void refresh() {
        int idx = act.selectedBot();
        if (idx < 0 || idx >= act.snap.bots.size()) {
            if (!"none".equals(sig)) {
                sig = "none";
                listBox.removeAllViews();
                subtitle.setText("No bot selected");
            }
            return;
        }
        Snapshot.BotInfo b = act.snap.bots.get(idx);
        List<Snapshot.InvItem> inv = b.inventory;
        StringBuilder sb = new StringBuilder();
        sb.append(idx).append('|');
        for (Snapshot.InvItem it : inv) sb.append(it.id).append(':').append(it.count).append(':').append(it.worn ? '1' : '0').append(',');
        String s = sb.toString();
        if (s.equals(sig)) return;
        sig = s;
        listBox.removeAllViews();
        if (inv.isEmpty()) {
            subtitle.setText("Inventory empty");
            TextView empty = Ui.hint(act, "No items in inventory yet.");
            empty.setTextColor(Ui.TABLE_TEXT2);
            empty.setPadding(0, Ui.dp(6), 0, Ui.dp(6));
            listBox.addView(empty, Ui.matchWidth());
            return;
        }
        subtitle.setText(inv.size() + (inv.size() == 1 ? " item" : " items"));
        for (Snapshot.InvItem it : inv) {
            final int itemId = it.id;
            final int count = it.count;
            String name = it.name == null || it.name.isEmpty() ? ("item " + it.id) : it.name;
            LinearLayout row = Ui.row(act);
            row.setPadding(Ui.dp(10), Ui.dp(6), Ui.dp(10), Ui.dp(6));
            row.setBackground(Ui.shape(Ui.INSET, 8f, Ui.BORDER, 1f));
            TextView label = Ui.text(act, name.toLowerCase(Locale.US) + " : " + count, 12.5f, Ui.TABLE_TEXT, false);
            Ui.singleLine(label);
            row.addView(label, Ui.lp(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f));

            if (it.clothes) {
                final boolean worn = it.worn;
                TextView wear = Ui.button(act, worn ? "Un-wear" : "Wear", false, false);
                wear.setTextSize(11f);
                wear.setMinHeight(Ui.dp(26));
                wear.setPadding(Ui.dp(8), Ui.dp(4), Ui.dp(8), Ui.dp(4));
                wear.setOnClickListener(v -> {
                    if (worn) NativeBridge.unwearItem(idx, itemId);
                    else NativeBridge.wearItem(idx, itemId);
                    act.toast((worn ? "Un-wear " : "Wear ") + name);
                });
                LinearLayout.LayoutParams wlp = Ui.lp(ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT);
                wlp.leftMargin = Ui.dp(6);
                row.addView(wear, wlp);
            }

            TextView drop = Ui.button(act, "Drop", false, false);
            drop.setTextSize(11f);
            drop.setMinHeight(Ui.dp(26));
            drop.setPadding(Ui.dp(10), Ui.dp(4), Ui.dp(10), Ui.dp(4));
            drop.setOnClickListener(v -> {
                NativeBridge.dropItem(idx, itemId, count);
                act.toast("Drop " + count + " " + name);
            });
            LinearLayout.LayoutParams dlp = Ui.lp(ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT);
            dlp.leftMargin = Ui.dp(6);
            row.addView(drop, dlp);

            TextView trash = Ui.button(act, "Trash", false, true);
            trash.setTextSize(11f);
            trash.setMinHeight(Ui.dp(26));
            trash.setPadding(Ui.dp(10), Ui.dp(4), Ui.dp(10), Ui.dp(4));
            trash.setOnClickListener(v -> {
                NativeBridge.trashItem(idx, itemId, count);
                act.toast("Trash " + count + " " + name);
            });
            LinearLayout.LayoutParams tlp = Ui.lp(ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT);
            tlp.leftMargin = Ui.dp(5);
            row.addView(trash, tlp);

            LinearLayout.LayoutParams rlp = Ui.matchWidth();
            rlp.bottomMargin = Ui.dp(8);
            listBox.addView(row, rlp);
        }
    }
}
