package com.deepest.app;

import android.app.AlertDialog;
import android.graphics.Typeface;
import android.text.Editable;
import android.text.InputType;
import android.text.TextWatcher;
import android.util.Base64;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
import android.widget.EditText;
import android.widget.HorizontalScrollView;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;

import org.json.JSONObject;

import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.net.InetAddress;
import java.net.InetSocketAddress;
import java.net.Socket;
import java.util.ArrayList;
import java.util.Collections;
import java.util.HashMap;
import java.util.List;
import java.util.Locale;
import java.util.Map;
import java.util.Set;
import java.util.concurrent.ConcurrentHashMap;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import java.util.concurrent.atomic.AtomicInteger;

import javax.net.ssl.SSLSocket;
import javax.net.ssl.SSLSocketFactory;

public class ProxyScreen implements TabScreen {
    private static final List<String> POOL = new ArrayList<>();
    private static int selected = -1;
    private static String search = "";
    private static String message = "";
    private static boolean messageError = false;

    private static final float W_IP_MIN = 124f, W_PORT = 40f, W_USER = 82f, W_PASS = 64f, W_COUNTRY = 64f,
            W_COUNT = 58f, W_S5 = 50f, W_HTTP = 42f, W_GT = 28f, GAP = 6f;

    private static final String TARGET_HOST = "login.growtopiagame.com";
    private static final int TARGET_PORT = 443;
    private static final int TIMEOUT_MS = 2500;
    private static final int DEFAULT_MAX_BOTS = 5;

    private enum Dot { UNKNOWN, OK, FAIL }

    private static final Map<String, Dot[]> CHECKS = new ConcurrentHashMap<>();
    private static final Map<String, String> COUNTRY = new ConcurrentHashMap<>();
    private static final Set<String> COUNTRY_PENDING = Collections.newSetFromMap(new ConcurrentHashMap<String, Boolean>());
    private static final Map<String, Integer> MAX_BOTS = new ConcurrentHashMap<>();
    private static final ExecutorService IO = Executors.newFixedThreadPool(4);

    private final MainActivity act;
    private LinearLayout rowsBox;
    private int ipColPx;
    private int tableW;
    private TextView totalView, messageView;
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

    private static String proxyKey(ProxyInfo p) {
        return (p.host + "|" + p.port).toLowerCase(Locale.US);
    }

    @Override
    public View build() {
        syncPoolToNative();
        LinearLayout root = Ui.col(act);
        root.setBackgroundColor(Ui.BG);
        root.setPadding(Ui.dp(12), Ui.dp(12), Ui.dp(12), Ui.dp(12));

        LinearLayout card = Ui.card(act);

        searchInput = Ui.input(act, "Search proxies");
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
        card.addView(spaceY(8));

        messageView = Ui.text(act, message, 11.5f, messageError ? Ui.DANGER : Ui.SUCCESS, false);
        messageView.setPadding(0, Ui.dp(2), 0, Ui.dp(4));
        card.addView(messageView, Ui.matchWidth());

        ScrollView tableScroll = new ScrollView(act);
        tableScroll.setVerticalScrollBarEnabled(true);
        HorizontalScrollView tableHScroll = new HorizontalScrollView(act);
        tableHScroll.setHorizontalScrollBarEnabled(true);
        tableHScroll.setFillViewport(true);
        int avail = Math.max(0, Ui.widthPx() - Ui.dp(20) - Ui.dp(24));
        int fixed = Ui.dp(W_PORT + W_USER + W_PASS + W_COUNTRY + W_COUNT + W_S5 + W_HTTP + W_GT)
                + Ui.dp(GAP * 8f);
        ipColPx = Math.max(Ui.dp(W_IP_MIN), avail - fixed);
        tableW = ipColPx + fixed;
        LinearLayout tableBody = Ui.col(act);
        LinearLayout header = Ui.row(act);
        header.setPadding(0, Ui.dp(6), 0, Ui.dp(6));
        header.addView(headCell("IP Addr"), colLp(ipColPx, false));
        header.addView(headCell("Port"), colLp(Ui.dp(W_PORT), false));
        header.addView(headCell("Username"), colLp(Ui.dp(W_USER), false));
        header.addView(headCell("Password"), colLp(Ui.dp(W_PASS), false));
        header.addView(headCell("Country"), colLp(Ui.dp(W_COUNTRY), false));
        header.addView(headCell("Count"), colLp(Ui.dp(W_COUNT), false));
        header.addView(headCell("socks5"), colLp(Ui.dp(W_S5), false));
        header.addView(headCell("http"), colLp(Ui.dp(W_HTTP), false));
        header.addView(headCell("gt"), colLp(Ui.dp(W_GT), true));
        tableBody.addView(header, Ui.lp(tableW, ViewGroup.LayoutParams.WRAP_CONTENT));
        tableBody.addView(Ui.divider(act), Ui.lp(tableW, ViewGroup.LayoutParams.WRAP_CONTENT));
        rowsBox = Ui.col(act);
        tableBody.addView(rowsBox, Ui.lp(tableW, ViewGroup.LayoutParams.WRAP_CONTENT));
        tableHScroll.addView(tableBody, new HorizontalScrollView.LayoutParams(
                tableW, ViewGroup.LayoutParams.WRAP_CONTENT));
        tableScroll.addView(tableHScroll, new ScrollView.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT));
        card.addView(tableScroll, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, 0, 1f));

        totalView = Ui.label(act, "0 proxies", Ui.TABLE_HEAD, 11f);
        totalView.setTypeface(Typeface.MONOSPACE);
        totalView.setPadding(0, Ui.dp(8), 0, Ui.dp(4));
        card.addView(totalView, Ui.matchWidth());

        LinearLayout toolbar = Ui.row(act);
        LinearLayout.LayoutParams tlp = Ui.matchWidth();
        tlp.topMargin = Ui.dp(4);
        TextView addBtn = compactButton("+ Add Proxy", true, false);
        addBtn.setOnClickListener(v -> showAddDialog());
        toolbar.addView(addBtn, compactLp(0));
        removeBtn = compactButton("Remove", false, true);
        removeBtn.setOnClickListener(v -> {
            List<ProxyInfo> entries = parsePool();
            if (selected >= 0 && selected < entries.size()) {
                String raw = entries.get(selected).raw;
                POOL.remove(raw);
                CHECKS.remove(raw);
                MAX_BOTS.remove(raw);
                selected = -1;
                message = "Proxy removed from pool.";
                messageError = false;
                syncPoolToNative();
                rebuildRows();
            }
        });
        toolbar.addView(removeBtn, compactLp(6));
        TextView clearBtn = compactButton("Clear", false, true);
        clearBtn.setOnClickListener(v -> {
            POOL.clear();
            CHECKS.clear();
            MAX_BOTS.clear();
            selected = -1;
            message = "Proxy pool cleared.";
            messageError = false;
            syncPoolToNative();
            rebuildRows();
        });
        toolbar.addView(clearBtn, compactLp(6));
        View spacer = new View(act);
        toolbar.addView(spacer, Ui.lp(0, 1, 1f));
        TextView settingsBtn = compactButton("\u2699", false, false);
        settingsBtn.setOnClickListener(v -> {
            List<ProxyInfo> entries = parsePool();
            if (selected < 0 || selected >= entries.size()) {
                message = "Select a proxy first to change max bots.";
                messageError = true;
                rebuildRows();
                return;
            }
            showMaxDialog(entries.get(selected));
        });
        toolbar.addView(settingsBtn, compactLp(0));
        TextView checkBtn = compactButton("Check Proxy", false, false);
        checkBtn.setOnClickListener(v -> checkProxies());
        toolbar.addView(checkBtn, compactLp(6));
        card.addView(toolbar, tlp);

        root.addView(card, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, 0, 1f));

        rebuildRows();
        return root;
    }

    private TextView compactButton(String label, boolean accent, boolean danger) {
        TextView b = Ui.button(act, label, accent, danger);
        b.setTextSize(11f);
        b.setMinHeight(Ui.dp(28));
        b.setPadding(Ui.dp(8), Ui.dp(4), Ui.dp(8), Ui.dp(4));
        return b;
    }

    private LinearLayout.LayoutParams compactLp(int leftMarginDp) {
        LinearLayout.LayoutParams lp = Ui.lp(ViewGroup.LayoutParams.WRAP_CONTENT, Ui.dp(28));
        lp.leftMargin = Ui.dp(leftMarginDp);
        return lp;
    }

    private View spaceY(int dp) {
        View v = new View(act);
        v.setLayoutParams(new LinearLayout.LayoutParams(1, Ui.dp(dp)));
        return v;
    }

    private TextView headCell(String text) {
        TextView t = Ui.text(act, text, 10.5f, Ui.TABLE_HEAD, true);
        t.setMaxLines(1);
        t.setEllipsize(android.text.TextUtils.TruncateAt.END);
        return t;
    }

    private LinearLayout.LayoutParams colLp(int widthPx, boolean last) {
        LinearLayout.LayoutParams lp = Ui.lp(widthPx, ViewGroup.LayoutParams.WRAP_CONTENT);
        if (!last) lp.rightMargin = Ui.dp(GAP);
        return lp;
    }

    private TextView cell(String text, int color, boolean bold) {
        TextView t = Ui.text(act, text, 11.5f, color, bold);
        t.setMaxLines(1);
        t.setEllipsize(android.text.TextUtils.TruncateAt.END);
        t.setPadding(0, Ui.dp(6), Ui.dp(4), Ui.dp(6));
        return t;
    }

    private static int maxFor(ProxyInfo p) {
        Integer cur = MAX_BOTS.get(p.raw);
        return cur == null ? DEFAULT_MAX_BOTS : cur;
    }

    private static Map<String, Integer> buildUsageCounts(List<Snapshot.BotInfo> bots) {
        Map<String, Integer> counts = new HashMap<>();
        if (bots == null) return counts;
        for (Snapshot.BotInfo b : bots) {
            if (b == null) continue;
            ProxyInfo bp = parseProxy(b.proxy);
            if (bp == null) continue;
            String key = proxyKey(bp);
            Integer cur = counts.get(key);
            counts.put(key, cur == null ? 1 : cur + 1);
        }
        return counts;
    }

    private static void syncPoolToNative() {
        List<ProxyInfo> entries = parsePoolStatic();
        StringBuilder sb = new StringBuilder();
        for (ProxyInfo e : entries) {
            if (sb.length() > 0) sb.append('\n');
            sb.append(maxFor(e)).append('\t').append(e.raw);
        }
        NativeBridge.setProxyPool(sb.toString());
    }

    private static List<ProxyInfo> parsePoolStatic() {
        List<ProxyInfo> out = new ArrayList<>();
        for (String line : POOL) {
            ProxyInfo p = parseProxy(line);
            if (p != null) out.add(p);
        }
        return out;
    }

    public static String pickAvailableProxy(MainActivity act) {
        List<ProxyInfo> entries = new ArrayList<>();
        for (String line : POOL) {
            ProxyInfo p = parseProxy(line);
            if (p != null) entries.add(p);
        }
        if (entries.isEmpty()) return "";
        List<Snapshot.BotInfo> bots = act == null || act.snap == null
                ? Collections.<Snapshot.BotInfo>emptyList() : act.snap.bots;
        Map<String, Integer> usage = buildUsageCounts(bots);
        for (ProxyInfo e : entries) {
            int used = usage.containsKey(proxyKey(e)) ? usage.get(proxyKey(e)) : 0;
            if (used < maxFor(e)) return e.raw;
        }
        return "";
    }

    private int dotColor(Dot d) {
        if (d == Dot.OK) return 0xFF4CD964;
        if (d == Dot.FAIL) return 0xFFFF5252;
        return Ui.MUTED;
    }

    private TextView dotCell(Dot d, int widthPx, boolean last) {
        String glyph = d == Dot.OK ? "\u2713" : (d == Dot.FAIL ? "\u2715" : "\u2022");
        TextView t = Ui.text(act, glyph, 14f, dotColor(d), true);
        t.setGravity(Gravity.CENTER);
        t.setPadding(0, Ui.dp(6), 0, Ui.dp(6));
        t.setLayoutParams(colLp(widthPx, last));
        return t;
    }

    private void ensureCountry(String host) {
        if (host == null || host.isEmpty() || COUNTRY.containsKey(host)) return;
        if (!COUNTRY_PENDING.add(host)) return;
        IO.execute(() -> {
            String country = "-";
            try {
                String ip = InetAddress.getByName(host).getHostAddress();
                String raw = HttpBridge.request("GET",
                        "http://ip-api.com/json/" + ip + "?fields=country", "", "", null);
                int sep = raw.indexOf("\n\n");
                if (raw.startsWith("200\n") && sep >= 0) {
                    JSONObject o = new JSONObject(raw.substring(sep + 2));
                    String c = o.optString("country", "").trim();
                    if (!c.isEmpty()) country = c;
                }
            } catch (Exception ignored) {
            }
            COUNTRY.put(host, country);
            COUNTRY_PENDING.remove(host);
            act.runOnUiThread(() -> {
                if (rowsBox != null) rebuildRows();
            });
        });
    }

    private void rebuildRows() {
        if (rowsBox == null) return;
        List<ProxyInfo> entries = parsePool();
        if (selected >= entries.size()) selected = -1;
        Map<String, Integer> usage = buildUsageCounts(act.snap == null ? null : act.snap.bots);
        rowsBox.removeAllViews();
        String query = trim(search).toLowerCase(Locale.US);
        int shown = 0;
        for (int i = 0; i < entries.size(); ++i) {
            final int idx = i;
            ProxyInfo e = entries.get(i);
            String country = COUNTRY.get(e.host);
            if (country == null) {
                ensureCountry(e.host);
                country = "...";
            }
            if (!query.isEmpty()) {
                String hay = (e.host + " " + e.user + " " + country).toLowerCase(Locale.US);
                if (!hay.contains(query)) continue;
            }
            Dot[] check = CHECKS.get(e.raw);
            if (check == null) check = new Dot[]{Dot.UNKNOWN, Dot.UNKNOWN, Dot.UNKNOWN};
            Integer countObj = usage.get(proxyKey(e));
            final int useCount = countObj == null ? 0 : countObj;
            LinearLayout r = Ui.row(act);
            r.setPadding(Ui.dp(8), 0, Ui.dp(8), 0);
            r.setBackground(selected == i ? Ui.shape(Ui.ROW_ACTIVE, 8f, Ui.BORDER_SOFT, 1f)
                    : Ui.shape(Ui.INSET, 8f, Ui.BORDER, 1f));
            r.setClickable(true);
            r.setOnClickListener(v -> {
                selected = idx;
                rebuildRows();
            });
            r.addView(cell(e.host, Ui.TABLE_TEXT, selected == i), colLp(ipColPx, false));
            r.addView(cell(String.valueOf(e.port), Ui.TABLE_TEXT, false), colLp(Ui.dp(W_PORT), false));
            r.addView(cell(e.user.isEmpty() ? "-" : e.user, Ui.TABLE_TEXT, false), colLp(Ui.dp(W_USER), false));
            r.addView(cell(e.pass.isEmpty() ? "-" : "****", Ui.TABLE_TEXT, false), colLp(Ui.dp(W_PASS), false));
            r.addView(cell(country, Ui.TABLE_TEXT2, false), colLp(Ui.dp(W_COUNTRY), false));

            LinearLayout countBox = Ui.row(act);
            countBox.setLayoutParams(colLp(Ui.dp(W_COUNT), false));
            TextView countCell = cell(String.valueOf(useCount), Ui.TABLE_TEXT, false);
            countCell.setLayoutParams(Ui.lp(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f));
            countBox.addView(countCell);
            r.addView(countBox);

            r.addView(dotCell(check[0], Ui.dp(W_S5), false));
            r.addView(dotCell(check[1], Ui.dp(W_HTTP), false));
            r.addView(dotCell(check[2], Ui.dp(W_GT), true));
            rowsBox.addView(r, Ui.lp(tableW, ViewGroup.LayoutParams.WRAP_CONTENT));
            if (i + 1 < entries.size()) rowsBox.addView(Ui.divider(act), Ui.lp(tableW, ViewGroup.LayoutParams.WRAP_CONTENT));
            ++shown;
        }
        if (shown == 0) {
            TextView empty = Ui.hint(act, entries.isEmpty()
                    ? "No proxies in pool. Add a proxy to get started."
                    : "No proxies match this search.");
            empty.setTextColor(Ui.TABLE_TEXT2);
            empty.setPadding(Ui.dp(4), Ui.dp(12), Ui.dp(4), Ui.dp(12));
            rowsBox.addView(empty, Ui.lp(tableW, ViewGroup.LayoutParams.WRAP_CONTENT));
        }
        totalView.setText(entries.size() + (entries.size() == 1 ? " proxy" : " proxies"));
        if (removeBtn != null) removeBtn.setAlpha(selected >= 0 ? 1f : 0.45f);
        if (messageView != null) {
            messageView.setText(message);
            messageView.setTextColor(messageError ? Ui.DANGER : Ui.SUCCESS);
        }
    }

    private void checkProxies() {
        List<ProxyInfo> entries = parsePool();
        if (entries.isEmpty()) {
            message = "Add a proxy before checking.";
            messageError = true;
            rebuildRows();
            return;
        }
        final List<ProxyInfo> targets = new ArrayList<>();
        if (selected >= 0 && selected < entries.size()) {
            targets.add(entries.get(selected));
        } else {
            targets.addAll(entries);
        }
        for (ProxyInfo p : targets) CHECKS.remove(p.raw);
        message = "Checking " + targets.size() + (targets.size() == 1 ? " proxy..." : " proxies...");
        messageError = false;
        rebuildRows();
        final AtomicInteger left = new AtomicInteger(targets.size());
        for (ProxyInfo p : targets) {
            IO.execute(() -> {
                Dot[] result = testProxy(p);
                CHECKS.put(p.raw, result);
                boolean done = left.decrementAndGet() == 0;
                act.runOnUiThread(() -> {
                    if (done) {
                        message = "Proxy check finished.";
                        messageError = false;
                    }
                    if (rowsBox != null) rebuildRows();
                });
            });
        }
    }

    private static Dot[] testProxy(ProxyInfo p) {
        Dot[] out = new Dot[]{Dot.FAIL, Dot.FAIL, Dot.FAIL};
        Socket socksSocket = null;
        Socket httpSocket = null;
        try {
            socksSocket = openSocks5(p, TARGET_HOST, TARGET_PORT);
            out[0] = Dot.OK;
        } catch (Exception ignored) {
            closeQuietly(socksSocket);
            socksSocket = null;
        }
        try {
            httpSocket = openHttpConnect(p, TARGET_HOST, TARGET_PORT);
            out[1] = Dot.OK;
        } catch (Exception ignored) {
            closeQuietly(httpSocket);
            httpSocket = null;
        }
        boolean tlsOk = false;
        if (socksSocket != null) {
            tlsOk = tlsHandshake(socksSocket, TARGET_HOST);
            socksSocket = null;
        }
        if (!tlsOk && httpSocket != null) {
            tlsOk = tlsHandshake(httpSocket, TARGET_HOST);
            httpSocket = null;
        }
        out[2] = tlsOk ? Dot.OK : Dot.FAIL;
        closeQuietly(socksSocket);
        closeQuietly(httpSocket);
        return out;
    }

    private static Socket openSocks5(ProxyInfo p, String targetHost, int targetPort) throws Exception {
        Socket s = new Socket();
        try {
            s.connect(new InetSocketAddress(p.host, p.port), TIMEOUT_MS);
            s.setSoTimeout(TIMEOUT_MS);
            OutputStream out = s.getOutputStream();
            InputStream in = s.getInputStream();
            boolean useAuth = !p.user.isEmpty();
            out.write(5);
            out.write(useAuth ? 2 : 1);
            out.write(0);
            if (useAuth) out.write(2);
            out.flush();
            byte[] head = readFully(in, 2);
            if ((head[0] & 0xff) != 5) throw new IOException("bad socks version");
            int method = head[1] & 0xff;
            if (method == 2) {
                if (!useAuth) throw new IOException("socks auth required");
                byte[] u = p.user.getBytes("UTF-8");
                byte[] pw = p.pass.getBytes("UTF-8");
                if (u.length > 255 || pw.length > 255) throw new IOException("credentials too long");
                out.write(1);
                out.write(u.length);
                out.write(u);
                out.write(pw.length);
                out.write(pw);
                out.flush();
                byte[] ar = readFully(in, 2);
                if ((ar[0] & 0xff) != 1 || (ar[1] & 0xff) != 0) throw new IOException("socks auth failed");
            } else if (method != 0) {
                throw new IOException("no acceptable socks method");
            }
            byte[] host = targetHost.getBytes("UTF-8");
            if (host.length > 255) throw new IOException("target too long");
            out.write(5);
            out.write(1);
            out.write(0);
            out.write(3);
            out.write(host.length);
            out.write(host);
            out.write((targetPort >> 8) & 0xff);
            out.write(targetPort & 0xff);
            out.flush();
            byte[] rep = readFully(in, 4);
            if ((rep[0] & 0xff) != 5 || (rep[1] & 0xff) != 0) throw new IOException("socks connect failed");
            int atyp = rep[3] & 0xff;
            int skip;
            if (atyp == 1) skip = 4 + 2;
            else if (atyp == 4) skip = 16 + 2;
            else if (atyp == 3) {
                int len = in.read();
                if (len < 0) throw new IOException("socks reply truncated");
                skip = len + 2;
            } else {
                throw new IOException("bad socks address type");
            }
            readFully(in, skip);
            return s;
        } catch (Exception e) {
            closeQuietly(s);
            throw e;
        }
    }

    private static Socket openHttpConnect(ProxyInfo p, String targetHost, int targetPort) throws Exception {
        Socket s = new Socket();
        try {
            s.connect(new InetSocketAddress(p.host, p.port), TIMEOUT_MS);
            s.setSoTimeout(TIMEOUT_MS);
            OutputStream out = s.getOutputStream();
            InputStream in = s.getInputStream();
            StringBuilder req = new StringBuilder();
            req.append("CONNECT ").append(targetHost).append(':').append(targetPort).append(" HTTP/1.1\r\n");
            req.append("Host: ").append(targetHost).append(':').append(targetPort).append("\r\n");
            req.append("Proxy-Connection: Keep-Alive\r\n");
            if (!p.user.isEmpty()) {
                String cred = p.user + ":" + p.pass;
                String b64 = Base64.encodeToString(cred.getBytes("UTF-8"), Base64.NO_WRAP);
                req.append("Proxy-Authorization: Basic ").append(b64).append("\r\n");
            }
            req.append("\r\n");
            out.write(req.toString().getBytes("UTF-8"));
            out.flush();
            String status = readLine(in);
            if (status == null) throw new IOException("empty proxy response");
            String[] parts = status.split(" ");
            if (parts.length < 2) throw new IOException("bad proxy status");
            int code;
            try {
                code = Integer.parseInt(parts[1]);
            } catch (Exception e) {
                throw new IOException("bad proxy code");
            }
            if (code < 200 || code >= 300) throw new IOException("http proxy status " + code);
            return s;
        } catch (Exception e) {
            closeQuietly(s);
            throw e;
        }
    }

    private static boolean tlsHandshake(Socket tunnel, String host) {
        SSLSocket ssl = null;
        try {
            SSLSocketFactory f = (SSLSocketFactory) SSLSocketFactory.getDefault();
            ssl = (SSLSocket) f.createSocket(tunnel, host, TARGET_PORT, true);
            ssl.setSoTimeout(TIMEOUT_MS);
            ssl.startHandshake();
            return true;
        } catch (Exception e) {
            return false;
        } finally {
            if (ssl != null) {
                try { ssl.close(); } catch (Exception ignored) {}
            } else {
                closeQuietly(tunnel);
            }
        }
    }

    private static byte[] readFully(InputStream in, int n) throws IOException {
        byte[] b = new byte[n];
        int off = 0;
        while (off < n) {
            int r = in.read(b, off, n - off);
            if (r < 0) throw new IOException("stream closed");
            off += r;
        }
        return b;
    }

    private static String readLine(InputStream in) throws IOException {
        StringBuilder sb = new StringBuilder();
        int b;
        while ((b = in.read()) >= 0) {
            if (b == '\n') break;
            if (b != '\r') sb.append((char) b);
            if (sb.length() > 512) break;
        }
        return sb.length() == 0 ? null : sb.toString();
    }

    private static void closeQuietly(Socket s) {
        if (s == null) return;
        try { s.close(); } catch (Exception ignored) {}
    }

    private void showAddDialog() {
        LinearLayout content = Ui.col(act);
        content.setPadding(Ui.dp(16), Ui.dp(6), Ui.dp(16), Ui.dp(12));
        content.addView(Ui.section(act, "Proxy line"), Ui.matchWidth());
        content.addView(Ui.hint(act, "host:port or host:port:user:pass"), Ui.matchWidth());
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
            message = "Proxy added to pool.";
            messageError = false;
            syncPoolToNative();
            if (holder[0] != null) holder[0].dismiss();
            rebuildRows();
        });
        holder[0] = act.showDialog("Add Proxy", content);
    }

    private void showMaxDialog(ProxyInfo e) {
        LinearLayout content = Ui.col(act);
        content.setPadding(Ui.dp(16), Ui.dp(6), Ui.dp(16), Ui.dp(12));
        content.addView(Ui.section(act, "Max bots per proxy"), Ui.matchWidth());
        content.addView(Ui.hint(act, e.host + ":" + e.port), Ui.matchWidth());
        int currentMax = maxFor(e);
        EditText field = Ui.input(act, "5");
        field.setInputType(InputType.TYPE_CLASS_NUMBER);
        field.setText(String.valueOf(currentMax));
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
        TextView save = Ui.button(act, "Save", true, false);
        save.setOnClickListener(v -> {
            int value;
            try {
                value = Integer.parseInt(trim(field.getText().toString()));
            } catch (Exception ex) {
                value = -1;
            }
            if (value < 1 || value > 999) {
                msg.setText("Enter a number from 1 to 999.");
                return;
            }
            MAX_BOTS.put(e.raw, value);
            message = "Max bots for " + e.host + " set to " + value + ".";
            messageError = false;
            syncPoolToNative();
            if (holder[0] != null) holder[0].dismiss();
            rebuildRows();
        });
        btns.addView(save, Ui.lp(0, Ui.dp(32), 1f));
        TextView cancel = Ui.button(act, "Cancel", false, false);
        LinearLayout.LayoutParams clp = Ui.lp(0, Ui.dp(32), 1f);
        clp.leftMargin = Ui.dp(8);
        cancel.setOnClickListener(v -> {
            if (holder[0] != null) holder[0].dismiss();
        });
        btns.addView(cancel, clp);
        content.addView(btns, blp);
        holder[0] = act.showDialog("Proxy Settings", content);
    }

    @Override
    public void refresh() {
    }
}
