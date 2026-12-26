package com.deepest.app;

import android.text.Editable;
import android.text.TextWatcher;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
import android.widget.EditText;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;

import org.json.JSONArray;
import org.json.JSONObject;

import java.util.ArrayList;
import java.util.List;

public class ItemsDbScreen implements TabScreen {
    private final MainActivity act;
    private static String query = "";
    private static final int PAGE = 250;

    private static final class Item {
        int id;
        String name;
    }

    private LinearLayout listBox;
    private TextView summary;
    private TextView loadMore;

    public ItemsDbScreen(MainActivity act) {
        this.act = act;
    }

    @Override
    public View build() {
        LinearLayout root = Ui.col(act);
        root.setBackgroundColor(Ui.BG);
        root.setPadding(Ui.dp(10), Ui.dp(8), Ui.dp(10), Ui.dp(8));

        LinearLayout head = Ui.row(act);
        head.setGravity(Gravity.CENTER_VERTICAL);
        TextView title = Ui.bold(act, "ITEMS DB", Ui.MUTED, 10f);
        title.setLetterSpacing(0.08f);
        head.addView(title, Ui.lp(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f));
        summary = Ui.text(act, "", 11.5f, Ui.TEXT_SECONDARY, false);
        head.addView(summary);
        root.addView(head, Ui.matchWidth());

        EditText search = Ui.inputValue(act, "Cari nama atau ID item...", query);
        search.addTextChangedListener(new TextWatcher() {
            @Override public void beforeTextChanged(CharSequence s, int a, int b, int c) {}
            @Override public void onTextChanged(CharSequence s, int a, int b, int c) {}
            @Override public void afterTextChanged(Editable s) {
                String q = s.toString().trim();
                if (q.equals(query)) return;
                query = q;
                fetch(0, true);
            }
        });
        LinearLayout.LayoutParams slp = Ui.matchWidth();
        slp.topMargin = Ui.dp(6);
        root.addView(search, slp);

        ScrollView sv = new ScrollView(act);
        sv.setVerticalScrollBarEnabled(false);
        listBox = Ui.col(act);
        sv.addView(listBox, new ScrollView.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT));
        LinearLayout.LayoutParams vlp = new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, 0, 1f);
        vlp.topMargin = Ui.dp(6);
        root.addView(sv, vlp);

        fetch(0, true);
        return root;
    }

    private void fetch(int offset, boolean reset) {
        String json = NativeBridge.itemDbQuery(query, offset, PAGE);
        int tot = 0;
        List<Item> batch = new ArrayList<>();
        try {
            JSONObject o = new JSONObject(json == null || json.isEmpty() ? "{}" : json);
            tot = o.optInt("total", 0);
            JSONArray arr = o.optJSONArray("items");
            if (arr != null) {
                for (int i = 0; i < arr.length(); ++i) {
                    JSONObject io = arr.optJSONObject(i);
                    if (io == null) continue;
                    Item it = new Item();
                    it.id = io.optInt("id", 0);
                    it.name = io.optString("name", "");
                    batch.add(it);
                }
            }
        } catch (Exception ignored) {}
        if (listBox == null) return;
        if (reset) {
            listBox.removeAllViews();
            loadMore = null;
        }
        if (!reset && loadMore != null) {
            listBox.removeView(loadMore);
            loadMore = null;
        }
        int shownBefore = reset ? 0 : Math.max(0, listBox.getChildCount());
        if (shownBefore == 0 && batch.isEmpty()) {
            TextView empty = Ui.hint(act, "Item tidak ditemukan.");
            empty.setPadding(0, Ui.dp(6), 0, Ui.dp(6));
            listBox.addView(empty, Ui.matchWidth());
        }
        for (Item it : batch) {
            LinearLayout.LayoutParams rlp = Ui.matchWidth();
            rlp.topMargin = Ui.dp(3);
            listBox.addView(buildRow(it), rlp);
        }
        int shown = shownBefore + batch.size();
        if (tot > shown) {
            loadMore = Ui.button(act, "Load more  (" + shown + " / " + tot + ")", false, false);
            loadMore.setTextSize(11.5f);
            loadMore.setOnClickListener(v -> fetch(shown, false));
            LinearLayout.LayoutParams llp = Ui.matchWidth();
            llp.topMargin = Ui.dp(8);
            listBox.addView(loadMore, llp);
        }
        View spacer = new View(act);
        spacer.setLayoutParams(new LinearLayout.LayoutParams(1, Ui.dp(8)));
        listBox.addView(spacer);
        if (summary != null) {
            summary.setText(tot + (tot == 1 ? " item" : " items"));
        }
    }

    private View buildRow(Item it) {
        LinearLayout r = Ui.row(act);
        r.setGravity(Gravity.CENTER_VERTICAL);
        r.setPadding(Ui.dp(8), Ui.dp(4), Ui.dp(8), Ui.dp(4));
        r.setBackground(Ui.shape(Ui.INSET, 2f, Ui.BORDER_SOFT, 1f));
        TextView name = Ui.text(act, it.name, 12.5f, Ui.TEXT, false);
        Ui.singleLine(name);
        r.addView(name, Ui.lp(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f));
        TextView id = Ui.text(act, String.valueOf(it.id), 12f, Ui.ACCENT_SOFT, true);
        LinearLayout.LayoutParams ilp = Ui.lp(ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        ilp.leftMargin = Ui.dp(8);
        r.addView(id, ilp);
        return r;
    }

    @Override
    public void refresh() {
    }
}
