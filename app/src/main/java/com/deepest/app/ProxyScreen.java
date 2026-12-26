package com.deepest.app;

import android.app.AlertDialog;
import android.text.Editable;
import android.text.TextWatcher;
import android.view.View;
import android.view.ViewGroup;
import android.widget.EditText;
import android.widget.HorizontalScrollView;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;

import java.util.ArrayList;
import java.util.List;
import java.util.Locale;

public class ProxyScreen implements TabScreen {
    private static final List<String> POOL = new ArrayList<>();
    private static int selected = -1;
    private static String search = "";
    private static String message = "";
    private static boolean messageError = false;

    private static final float W_IP_MIN = 150f, W_PORT = 52f, W_USER = 96f, W_PASS = 74f, W_SCHEME = 66f, W_STATUS = 54f;

    private final MainActivity act;
    private LinearLayout rowsBox;
    private int ipColPx;
    private TextView totalView, messageView, searchField;
    private TextView removeBtn;
    private EditText searchInput;

    public ProxyScreen(MainActivity act) {
        this.act = act;
    }

    private static final class ProxyInfo {
        String raw;
        String host = "";
        String user = "";
        String pass = "";
        int port = 0;
        boolean socks = true;
    }

    private static String trim(String s) {
        if (s == null) return "";
        return s.trim();
    }

    private static ProxyInfo parseProxy(String rawIn) {
        String line = trim(rawIn).replace("\r", "").replace("\n", "");
        if (line.isEmpty()) return null;
        ProxyInfo out = new ProxyInfo();
        out.raw = line;
        if (line.startsWith("socks5://")) {
            out.socks = true;
            line = line.substring(9);
        } else if (line.startsWith("socks://")) {
            out.socks = true;
            line = line.substring(8);
        } else if (line.startsWith("http://")) {
            out.socks = false;
            line = line.substring(7);
        }
        int c1 = line.indexOf(':');
        if (c1 <= 0) return null;
        int c2 = line.indexOf(':', c1 + 1);
        String portStr = c2 < 0 ? line.substring(c1 + 1) : line.substring(c1 + 1, c2);
        if (portStr.isEmpty()) return null;
        int port = 0;
        for (int i = 0; i < portStr.length(); ++i) {
            char ch = portStr.charAt(i);
            if (ch < '0' || ch > '9') return null;
            port = port * 10 + (ch - '0');
            if (port > 65535) return null;
        }
        if (port <= 0) return null;
        out.host = trim(line.substring(0, c1));
        out.port = port;
        if (c2 >= 0) {
            String rest = line.substring(c2 + 1);
            int c3 = rest.indexOf(':');
            if (c3 < 0) {
                out.user = rest;
                out.pass = "";
            } else {
                out.user = rest.substring(0, c3);
                out.pass = rest.substring(c3 + 1);
            }
        }
        if (out.host.isEmpty()) return null;
        if (!out.raw.contains("socks") && !out.raw.contains("http")) {
            out.socks = (out.port == 1080 || out.port == 1081 || out.port == 9050);
        }
        return out;
    }

    private List<ProxyInfo> parsePool() {
        List<ProxyInfo> out = new ArrayList<>();
        for (String line : POOL) {
            ProxyInfo p = parseProxy(line);
            if (p != null) out.add(p);
        }
        return out;
    }

    @Override
    public View build() {
        LinearLayout root = Ui.col(act);
        root.setBackgroundColor(Ui.BG);
        root.setPadding(Ui.dp(10), Ui.dp(8), Ui.dp(10), Ui.dp(10));

        LinearLayout card = Ui.card(act);

        searchInput = Ui.input(act, "Search for proxy..");
        searchInput.setText(search);
        searchInput.addTextChangedListener(new TextWatcher() {
            @Override public void beforeTextChanged(CharSequence s, int start, int count, int after) {}
            @Override public void onTextChanged(CharSequence s, int start, int before, int count) {}
            @Override public void afterTextChanged(Editable s) {
                search = s.toString();
                rebuildRows();
            }
        });
        card.addView(searchInput, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, Ui.dp(32)));
        card.addView(spaceY(4));

        messageView = Ui.text(act, message, 11.5f, messageError ? Ui.DANGER : Ui.SUCCESS, false);
        messageView.setPadding(0, Ui.dp(2), 0, Ui.dp(2));
        card.addView(messageView, Ui.matchWidth());

        HorizontalScrollView tableScroll = new HorizontalScrollView(act);
        tableScroll.setHorizontalScrollBarEnabled(false);
        tableScroll.setFillViewport(true);
        int avail = Math.max(0, Ui.widthPx() - Ui.dp(20) - Ui.dp(24));
        int fixed = Ui.dp(W_PORT + W_USER + W_PASS + W_SCHEME + W_STATUS);
        ipColPx = Math.max(Ui.dp(W_IP_MIN), avail - fixed);
        LinearLayout tableBody = Ui.col(act);
        LinearLayout header = Ui.row(act);
        header.setPadding(0, Ui.dp(4), 0, Ui.dp(4));
        header.addView(headCell("IP Address"), colLp(ipColPx));
        header.addView(headCell("Port"), colLp(Ui.dp(W_PORT)));
        header.addView(headCell("Username"), colLp(Ui.dp(W_USER)));
        header.addView(headCell("Password"), colLp(Ui.dp(W_PASS)));
        header.addView(headCell("Scheme"), colLp(Ui.dp(W_SCHEME)));
        header.addView(headCell("Status"), colLp(Ui.dp(W_STATUS)));
        tableBody.addView(header, Ui.matchWidth());
        tableBody.addView(Ui.divider(act));
        rowsBox = Ui.col(act);
        ScrollView rowsScroll = new ScrollView(act);
        rowsScroll.setVerticalScrollBarEnabled(false);
        rowsScroll.addView(rowsBox, new ScrollView.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT));
        tableBody.addView(rowsScroll, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, 0, 1f));
        tableScroll.addView(tableBody, new HorizontalScrollView.LayoutParams(
                ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.MATCH_PARENT));
        card.addView(tableScroll, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, 0, 1f));

        totalView = Ui.label(act, "Total Proxies: 0", Ui.TEXT_SECONDARY, 11.5f);
        totalView.setPadding(0, Ui.dp(6), 0, Ui.dp(4));
        card.addView(totalView, Ui.matchWidth());

        LinearLayout toolbar = Ui.row(act);
        LinearLayout.LayoutParams tlp = Ui.matchWidth();
        tlp.topMargin = Ui.dp(4);
        TextView addBtn = Ui.button(act, "+  Add Proxy", true, false);
        addBtn.setOnClickListener(v -> showAddDialog());
        toolbar.addView(addBtn, Ui.lp(0, Ui.dp(32), 1f));
        removeBtn = Ui.button(act, "Remove Selected", false, true);
        LinearLayout.LayoutParams rlp = Ui.lp(0, Ui.dp(32), 1f);
        rlp.leftMargin = Ui.dp(6);
        removeBtn.setOnClickListener(v -> {
            List<ProxyInfo> entries = parsePool();
            if (selected >= 0 && selected < entries.size()) {
                POOL.remove(entries.get(selected).raw);
                selected = -1;
                message = "Proxy removed from draft pool.";
                messageError = false;
                rebuildRows();
            }
        });
        toolbar.addView(removeBtn, rlp);
        TextView clearBtn = Ui.button(act, "Clear Pool", false, true);
        LinearLayout.LayoutParams clp = Ui.lp(0, Ui.dp(32), 1f);
        clp.leftMargin = Ui.dp(6);
        clearBtn.setOnClickListener(v -> {
            POOL.clear();
            selected = -1;
            message = "Draft pool cleared.";
            messageError = false;
            rebuildRows();
        });
        toolbar.addView(clearBtn, clp);
        card.addView(toolbar, tlp);

        root.addView(card, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, 0, 1f));

        rebuildRows();
        return root;
    }

    private View spaceY(int dp) {
        View v = new View(act);
        v.setLayoutParams(new LinearLayout.LayoutParams(1, Ui.dp(dp)));
        return v;
    }

    private TextView headCell(String text) {
        TextView t = Ui.text(act, text.toUpperCase(Locale.US), 9.5f, Ui.MUTED, true);
        t.setLetterSpacing(0.06f);
        t.setMaxLines(1);
        t.setEllipsize(android.text.TextUtils.TruncateAt.END);
        return t;
    }

    private LinearLayout.LayoutParams colLp(int widthPx) {
        return Ui.lp(widthPx, ViewGroup.LayoutParams.WRAP_CONTENT);
    }

    private TextView cell(String text, int color, boolean bold) {
        TextView t = Ui.text(act, text, 11.5f, color, bold);
        t.setMaxLines(1);
        t.setEllipsize(android.text.TextUtils.TruncateAt.END);
        t.setPadding(0, Ui.dp(4), Ui.dp(4), Ui.dp(4));
        return t;
    }

    private void rebuildRows() {
        if (rowsBox == null) return;
        List<ProxyInfo> entries = parsePool();
        if (selected >= entries.size()) selected = -1;
        rowsBox.removeAllViews();
        String query = trim(search).toLowerCase(Locale.US);
        int shown = 0;
        for (int i = 0; i < entries.size(); ++i) {
            final int idx = i;
            ProxyInfo e = entries.get(i);
            if (!query.isEmpty()) {
                String hay = (e.host + " " + e.user + " " + (e.socks ? "socks5" : "http")).toLowerCase(Locale.US);
                if (!hay.contains(query)) continue;
            }
            LinearLayout r = Ui.row(act);
            r.setPadding(Ui.dp(2), 0, Ui.dp(2), 0);
            r.setBackgroundColor(selected == i ? Ui.ROW_ACTIVE : 0x00000000);
            r.setClickable(true);
            r.setOnClickListener(v -> {
                selected = idx;
                rebuildRows();
            });
            r.addView(cell(e.host, selected == i ? Ui.ACCENT_SOFT : Ui.TEXT, selected == i), colLp(ipColPx));
            r.addView(cell(String.valueOf(e.port), Ui.TEXT, false), colLp(Ui.dp(W_PORT)));
            r.addView(cell(e.user.isEmpty() ? "-" : e.user, Ui.TEXT, false), colLp(Ui.dp(W_USER)));
            r.addView(cell(e.pass.isEmpty() ? "-" : "****", Ui.TEXT, false), colLp(Ui.dp(W_PASS)));
            r.addView(cell(e.socks ? "SOCKS5" : "HTTP", Ui.TEXT_SECONDARY, false), colLp(Ui.dp(W_SCHEME)));
            r.addView(cell("Draft", Ui.WARN, false), colLp(Ui.dp(W_STATUS)));
            rowsBox.addView(r, Ui.matchWidth());
            if (i + 1 < entries.size()) rowsBox.addView(Ui.divider(act));
            ++shown;
        }
        if (shown == 0) {
            TextView empty = Ui.hint(act, "No proxies in this draft pool.");
            empty.setPadding(Ui.dp(4), Ui.dp(12), Ui.dp(4), Ui.dp(12));
            rowsBox.addView(empty);
        }
        totalView.setText("Total Proxies: " + entries.size());
        if (removeBtn != null) removeBtn.setAlpha(selected >= 0 ? 1f : 0.45f);
        if (messageView != null) {
            messageView.setText(message);
            messageView.setTextColor(messageError ? Ui.DANGER : Ui.SUCCESS);
        }
    }

    private void showAddDialog() {
        LinearLayout content = Ui.col(act);
        content.setPadding(Ui.dp(16), Ui.dp(6), Ui.dp(16), Ui.dp(12));
        content.addView(Ui.section(act, "Add Proxy"), Ui.matchWidth());
        content.addView(Ui.hint(act, "Format: host:port   or   host:port:user:pass"), Ui.matchWidth());
        EditText field = Ui.input(act, "1.2.3.4:1080:user:pass");
        LinearLayout.LayoutParams flp = Ui.matchWidth();
        flp.topMargin = Ui.dp(8);
        content.addView(field, flp);
        TextView msg = Ui.text(act, "", 11.5f, Ui.DANGER, false);
        msg.setPadding(0, Ui.dp(4), 0, 0);
        content.addView(msg, Ui.matchWidth());

        final AlertDialog[] holder = new AlertDialog[1];
        LinearLayout btns = Ui.row(act);
        LinearLayout.LayoutParams blp = Ui.matchWidth();
        blp.topMargin = Ui.dp(8);
        TextView add = Ui.button(act, "Add", true, false);
        btns.addView(add, Ui.lp(0, Ui.dp(32), 1f));
        TextView cancel = Ui.button(act, "Cancel", false, false);
        LinearLayout.LayoutParams clp = Ui.lp(0, Ui.dp(32), 1f);
        clp.leftMargin = Ui.dp(8);
        cancel.setOnClickListener(v -> {
            if (holder[0] != null) holder[0].dismiss();
        });
        btns.addView(cancel, clp);
        content.addView(btns, blp);

        add.setOnClickListener(v -> {
            ProxyInfo p = parseProxy(field.getText().toString());
            if (p == null) {
                msg.setText("Invalid proxy line. Use host:port or host:port:user:pass.");
                return;
            }
            POOL.add(p.raw);
            message = "Proxy added to draft pool.";
            messageError = false;
            if (holder[0] != null) holder[0].dismiss();
            rebuildRows();
        });
        holder[0] = act.showDialog("Add Proxy", content);
    }

    @Override
    public void refresh() {
    }
}
