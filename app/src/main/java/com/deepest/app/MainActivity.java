package com.deepest.app;

import android.Manifest;
import android.app.Activity;
import android.app.AlertDialog;
import android.content.ClipData;
import android.content.ClipboardManager;
import android.content.Context;
import android.content.Intent;
import android.content.pm.PackageManager;
import android.graphics.Typeface;
import android.net.Uri;
import android.os.Build;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.os.SystemClock;
import android.provider.Settings;
import android.util.Log;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
import android.view.Window;
import android.view.WindowManager;
import android.widget.FrameLayout;
import android.widget.ImageView;
import android.widget.LinearLayout;
import android.widget.TextView;
import android.widget.Toast;

import org.json.JSONObject;

import java.io.File;
import java.io.FileOutputStream;
import java.io.InputStream;
import java.io.OutputStream;
import java.util.ArrayList;
import java.util.List;
import java.util.regex.Matcher;
import java.util.regex.Pattern;

public class MainActivity extends Activity {
    public static final int REQ_NOTIFICATIONS = 2002;

    public interface GoogleLoginCallback {
        void onToken(String token);
        void onMessage(String message, boolean error);
    }

    private static final String[] TAB_NAMES = {
            "Bots", "Fleet", "Proxy", "Lua Executor", "ItemsDB", "Settings"
    };
    private static final String GOOGLE_HELP =
            "Sign in with Google in the browser. After it finishes, copy the page URL (tap the address bar \u2192 Copy) "
                    + "or copy all text on the final page, then come back here.";

    public Snapshot snap = new Snapshot();
    public int selected = -1;
    public java.util.Set<Integer> automationSyncTargets = java.util.Collections.emptySet();

    private final Handler handler = new Handler(Looper.getMainLooper());
    private final Runnable ticker = new Runnable() {
        @Override public void run() {
            tick();
            handler.postDelayed(this, 400);
        }
    };

    private FrameLayout content;
    private final List<TextView> tabLabels = new ArrayList<>();
    private final List<View> tabUnderlines = new ArrayList<>();
    private TextView statusChip;
    private TabScreen currentScreen;
    private int currentTab = 0;
    private boolean resumed = false;
    private boolean pendingOverlay = false;
    private GoogleLoginCallback googleCallback;
    private String lastClipboard = "";
    private String lastGoogleClip = "";
    private String pendingGoogleRid = "";
    private String pendingGoogleWk = "";
    private boolean googleCheckBusy = false;
    private long lastClipboardCheck = 0;
    public boolean initialized = false;

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        Ui.init(this);
        Window w = getWindow();
        w.setStatusBarColor(Ui.BG);
        w.setNavigationBarColor(Ui.BG);
        w.setSoftInputMode(WindowManager.LayoutParams.SOFT_INPUT_ADJUST_RESIZE);

        ensureItemsAsset();
        initialized = NativeBridge.init(getFilesDir().getAbsolutePath(), getCacheDir().getAbsolutePath());
        if (!initialized) Log.w("Deepest", "items.dat could not be loaded");
        DiscordPresence.initialize(this);

        Ui.init(this);
        setContentView(buildRoot());
        reload();
        showTab(0);
        updateScreenSize();
        askNotificationPermission();
        if (!Settings.canDrawOverlays(this)) {
            // overlay permission is requested on demand from the Overlay button
        }
    }

    private void rebuildUi() {
        Ui.init(this);
        setContentView(buildRoot());
        reload();
        showTab(currentTab);
        updateScreenSize();
    }

    @Override
    protected void onResume() {
        super.onResume();
        resumed = true;
        DiscordPresence.attach(this);
        updateScreenSize();
        if (pendingOverlay && Settings.canDrawOverlays(this)) {
            pendingOverlay = false;
            BotService.showOverlay(this);
            moveTaskToBack(true);
            return;
        }
        handler.removeCallbacks(ticker);
        handler.post(ticker);
        reload();
    }

    @Override
    protected void onPause() {
        super.onPause();
        resumed = false;
        handler.removeCallbacks(ticker);
    }

    @Override
    protected void onDestroy() {
        DiscordPresence.shutdown();
        super.onDestroy();
    }

    @Override
    public void onConfigurationChanged(android.content.res.Configuration newConfig) {
        super.onConfigurationChanged(newConfig);
        rebuildUi();
    }

    private void updateScreenSize() {
        try {
            NativeBridge.setScreenSize(getResources().getDisplayMetrics().widthPixels,
                    getResources().getDisplayMetrics().heightPixels);
        } catch (Throwable ignored) {}
    }

    private void ensureItemsAsset() {
        File target = new File(getFilesDir(), "items.dat");
        if (target.exists() && target.length() > 200000) return;
        try (InputStream in = getAssets().open("items.dat");
             OutputStream out = new FileOutputStream(target)) {
            byte[] buf = new byte[65536];
            int n;
            while ((n = in.read(buf)) > 0) out.write(buf, 0, n);
        } catch (Exception e) {
            Log.e("Deepest", "Failed to copy items.dat asset", e);
        }
    }

    private void askNotificationPermission() {
        if (Build.VERSION.SDK_INT >= 33) {
            if (checkSelfPermission(Manifest.permission.POST_NOTIFICATIONS) != PackageManager.PERMISSION_GRANTED) {
                requestPermissions(new String[]{Manifest.permission.POST_NOTIFICATIONS}, REQ_NOTIFICATIONS);
            }
        }
    }

    private View buildRoot() {
        LinearLayout root = Ui.col(this);
        root.setBackgroundColor(Ui.BG);
        root.setLayoutParams(new ViewGroup.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT));

        LinearLayout bar = Ui.row(this);
        bar.setBackgroundColor(Ui.BG);
        bar.setPadding(Ui.dp(12), Ui.dp(8), Ui.dp(12), Ui.dp(4));
        bar.setLayoutParams(new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, Ui.dp(56)));

        boolean compact = Ui.compact();
        LinearLayout brand = Ui.row(this);
        ImageView logo = new ImageView(this);
        logo.setImageResource(R.mipmap.ic_launcher);
        int logoSize = Ui.dp(compact ? 26 : 32);
        LinearLayout.LayoutParams logoLp = new LinearLayout.LayoutParams(logoSize, logoSize);
        brand.addView(logo, logoLp);
        LinearLayout brandText = Ui.col(this);
        brandText.setPadding(Ui.dp(6), 0, 0, 0);
        brandText.setGravity(Gravity.CENTER_VERTICAL);
        TextView title = Ui.text(this, "Deepest", compact ? 17f : 19f, Ui.TEXT, true);
        brandText.addView(title);
        if (!compact && Ui.heightDp() >= 400) {
            TextView sub = Ui.text(this, "Multi-bot fleet", 10f, Ui.MUTED, false);
            brandText.addView(sub);
        }
        brand.addView(brandText);
        brand.setPadding(0, 0, compact ? Ui.dp(6) : Ui.dp(14), 0);
        bar.addView(brand, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT));

        LinearLayout tabRow = Ui.row(this);
        tabRow.setGravity(Gravity.CENTER_VERTICAL);
        for (int i = 0; i < TAB_NAMES.length; ++i) {
            final int idx = i;
            LinearLayout item = Ui.col(this);
            item.setGravity(Gravity.CENTER_HORIZONTAL);
            item.setPadding(Ui.dp(compact ? 2 : 4), Ui.dp(4), Ui.dp(compact ? 2 : 4), 0);
            item.setClickable(true);
            TextView tv = Ui.text(this, TAB_NAMES[i], compact ? 10.5f : 12.5f, Ui.TEXT_SECONDARY, false);
            tv.setGravity(Gravity.CENTER);
            tv.setSingleLine(true);
            tv.setEllipsize(android.text.TextUtils.TruncateAt.END);
            item.addView(tv, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT));
            View underline = new View(this);
            LinearLayout.LayoutParams ulp = new LinearLayout.LayoutParams(Ui.dp(compact ? 18 : 24), Ui.dp(2));
            ulp.topMargin = Ui.dp(5);
            underline.setLayoutParams(ulp);
            underline.setBackgroundColor(0x00000000);
            item.addView(underline);
            item.setOnClickListener(v -> showTab(idx));
            tabLabels.add(tv);
            tabUnderlines.add(underline);
            tabRow.addView(item, new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f));
        }
        LinearLayout.LayoutParams tslp = new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f);
        tslp.leftMargin = Ui.dp(compact ? 4 : 8);
        tslp.rightMargin = Ui.dp(compact ? 4 : 8);
        bar.addView(tabRow, tslp);

        statusChip = Ui.chip(this, "\u25CF Idle", Ui.MUTED);
        bar.addView(statusChip, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT));

        TextView overlayBtn = Ui.button(this, "Overlay", false, false);
        if (compact) overlayBtn.setPadding(Ui.dp(7), Ui.dp(4), Ui.dp(7), Ui.dp(4));
        overlayBtn.setOnClickListener(v -> openOverlayMode());
        LinearLayout.LayoutParams oblp = new LinearLayout.LayoutParams(ViewGroup.LayoutParams.WRAP_CONTENT, Ui.dp(32));
        oblp.leftMargin = Ui.dp(6);
        bar.addView(overlayBtn, oblp);

        TextView minBtn = Ui.button(this, "Minimize", false, false);
        if (compact) minBtn.setPadding(Ui.dp(7), Ui.dp(4), Ui.dp(7), Ui.dp(4));
        minBtn.setOnClickListener(v -> minimizeToBackground());
        LinearLayout.LayoutParams mblp = new LinearLayout.LayoutParams(ViewGroup.LayoutParams.WRAP_CONTENT, Ui.dp(32));
        mblp.leftMargin = Ui.dp(6);
        bar.addView(minBtn, mblp);

        root.addView(bar);
        root.addView(Ui.divider(this));

        content = new FrameLayout(this);
        LinearLayout.LayoutParams clp = new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, 0, 1f);
        root.addView(content, clp);
        return root;
    }

    public void showTab(int index) {
        if (index < 0 || index >= TAB_NAMES.length) index = 0;
        reloadInternal(false);
        currentTab = index;
        for (int i = 0; i < tabLabels.size(); ++i) {
            boolean active = i == index;
            tabLabels.get(i).setTextColor(active ? Ui.TEXT : Ui.TEXT_SECONDARY);
            tabLabels.get(i).setTypeface(active ? Ui.medium() : Typeface.DEFAULT);
            tabUnderlines.get(i).setBackground(i == index ? Ui.shape(Ui.ACCENT, 1) : null);
        }
        switch (index) {
            case 0: currentScreen = new BotsScreen(this); break;
            case 1: currentScreen = new DashboardScreen(this); break;
            case 2: currentScreen = new ProxyScreen(this); break;
            case 3: currentScreen = new LuaScreen(this); break;
            case 4: currentScreen = new ItemsDbScreen(this); break;
            default: currentScreen = new SettingsScreen(this); break;
        }
        content.removeAllViews();
        content.addView(currentScreen.build(), new FrameLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT));
        currentScreen.refresh();
    }

    private void tick() {
        reloadInternal(false);
        if (!resumed) return;
        if (currentTab == 0 || googleCallback != null) pollClipboard();
    }

    public void reload() {
        reloadInternal(true);
    }

    private void reloadInternal(boolean forceScreen) {
        Snapshot loaded = Snapshot.load();
        if (loaded.parseOk || snap.bots.isEmpty()) {
            snap = loaded;
        }
        if (snap.bots.isEmpty()) {
            selected = -1;
        } else if (selected < 0 || selected >= snap.bots.size()) {
            selected = 0;
        }
        updateTopBar();
        DiscordPresence.updateBotCount(snap.bots.size());
        if (currentScreen != null) currentScreen.refresh();
    }

    private void updateTopBar() {
        if (statusChip == null) return;
        int run = snap.runningCount();
        int total = snap.bots.size();
        int inWorld = snap.inWorldCount();
        if (run > 0) {
            statusChip.setText("\u25CF " + run + " running" + (inWorld > 0 ? " \u00B7 " + inWorld + " in world" : ""));
            statusChip.setTextColor(Ui.SUCCESS);
        } else if (snap.activeCount() > 0) {
            statusChip.setText("\u25CF " + snap.activeCount() + " lua active");
            statusChip.setTextColor(Ui.ACCENT_SOFT);
        } else {
            statusChip.setText(total > 0 ? "\u25CF " + total + " bots \u00B7 idle" : "\u25CF Idle");
            statusChip.setTextColor(Ui.MUTED);
        }
    }

    public int selectedBot() {
        if (snap.bots.isEmpty()) return -1;
        if (selected < 0 || selected >= snap.bots.size()) selected = 0;
        return selected;
    }

    public void selectBot(int index) {
        if (index < 0 || index >= snap.bots.size()) return;
        selected = index;
        if (currentScreen != null) currentScreen.refresh();
    }

    public void startBot(int index) {
        if (index < 0 || index >= snap.bots.size()) return;
        NativeBridge.startBot(index);
        BotService.ensure(this);
        reload();
    }

    public void stopBot(int index) {
        if (index < 0 || index >= snap.bots.size()) return;
        NativeBridge.stopBot(index);
        reload();
    }

    public void stopAllBots() {
        NativeBridge.stopAll();
        reload();
    }

    // Pushes only the fields that changed between the screen's build-time base and its
    // draft, merged onto the latest native automation config so a stale draft from one
    // screen never clobbers changes made on another screen.
    public void pushAutomationDiff(int index, AutomationConfig base, AutomationConfig next) {
        if (index < 0 || index >= snap.bots.size()) return;
        try {
            JSONObject baseJ = base.toJson();
            JSONObject nextJ = next.toJson();
            JSONObject patch = new JSONObject();
            java.util.Iterator<String> it = nextJ.keys();
            while (it.hasNext()) {
                String k = it.next();
                Object nv = nextJ.opt(k);
                Object bv = baseJ.opt(k);
                boolean changed = (bv == null) ? (nv != null) : !bv.equals(nv);
                if (changed && nv != null) patch.put(k, nv);
            }
            if (patch.length() > 0) {
                String patchJson = patch.toString();
                NativeBridge.patchBotAutomation(index, patchJson);
                for (Integer target : automationSyncTargets) {
                    if (target == null) continue;
                    int t = target;
                    if (t == index || t < 0 || t >= snap.bots.size()) continue;
                    NativeBridge.patchBotAutomation(t, patchJson);
                }
            }
        } catch (Exception ignored) {
        }
    }

    public void applyAutomationToSyncTargets(int sourceIndex) {
        reload();
        if (sourceIndex < 0 || sourceIndex >= snap.bots.size()) return;
        String full = snap.bots.get(sourceIndex).automation.toJson().toString();
        boolean changed = false;
        for (Integer target : automationSyncTargets) {
            if (target == null) continue;
            int t = target;
            if (t == sourceIndex || t < 0 || t >= snap.bots.size()) continue;
            NativeBridge.setBotAutomation(t, full);
            changed = true;
        }
        if (changed) reload();
    }

    public void warpBot(int index, String target) {
        if (index < 0 || index >= snap.bots.size()) return;
        NativeBridge.warpBot(index, target);
        reload();
    }

    public void leaveBot(int index) {
        if (index < 0 || index >= snap.bots.size()) return;
        NativeBridge.leaveBot(index);
        reload();
    }

    public void openOverlayMode() {
        if (!Settings.canDrawOverlays(this)) {
            pendingOverlay = true;
            try {
                Intent i = new Intent(Settings.ACTION_MANAGE_OVERLAY_PERMISSION,
                        Uri.parse("package:" + getPackageName()));
                startActivity(i);
            } catch (Exception e) {
                pendingOverlay = false;
                toast("Cannot open overlay permission settings");
            }
            return;
        }
        BotService.showOverlay(this);
        moveTaskToBack(true);
    }

    public void minimizeToBackground() {
        if (snap.activeCount() > 0) {
            BotService.ensure(this);
            toast("Bots keep running in background");
        }
        moveTaskToBack(true);
    }

    private String readClipboardText() {
        try {
            ClipboardManager cm = (ClipboardManager) getSystemService(Context.CLIPBOARD_SERVICE);
            if (cm == null) return "";
            ClipData clip = cm.getPrimaryClip();
            if (clip == null || clip.getItemCount() == 0) return "";
            CharSequence cs = clip.getItemAt(0).coerceToText(this);
            return cs == null ? "" : cs.toString().trim();
        } catch (Exception e) {
            return "";
        }
    }

    public static boolean looksLikeGoogleJson(String text) {
        if (text == null) return false;
        return text.contains("\"token\"") && (text.contains("\"status\"") || text.contains("\"accountType\"")
                || text.contains("\"accountAge\""));
    }

    public static String extractGoogleToken(String text) {
        if (text == null) return "";
        Matcher m = Pattern.compile("\"token\"\\s*:\\s*\"((?:[^\"\\\\]|\\\\.)*)\"").matcher(text);
        if (!m.find()) return "";
        String raw = m.group(1);
        try {
            String token = new JSONObject("{\"v\":\"" + raw + "\"}").getString("v");
            return token.replace('\r', ' ').replace('\n', ' ').trim();
        } catch (Exception e) {
            return "";
        }
    }

    private static String jsonField(String text, String key) {
        Matcher m = Pattern.compile("\"" + key + "\"\\s*:\\s*\"((?:[^\"\\\\]|\\\\.)*)\"").matcher(text);
        if (!m.find()) return "";
        try {
            return new JSONObject("{\"v\":\"" + m.group(1) + "\"}").getString("v");
        } catch (Exception e) {
            return "";
        }
    }

    private static String firstUrl(String text) {
        if (text == null) return "";
        Matcher m = Pattern.compile("https?://[^\\s\"'<>]+").matcher(text);
        if (!m.find()) return "";
        String url = m.group();
        while (!url.isEmpty() && ").,;".indexOf(url.charAt(url.length() - 1)) >= 0) {
            url = url.substring(0, url.length() - 1);
        }
        return url;
    }

    private void addClipboardBot(String token) {
        int idx = NativeBridge.addBot("", token);
        if (idx < 0) return;
        String proxy = ProxyScreen.pickAvailableProxy(this);
        if (!proxy.isEmpty()) NativeBridge.setBotExtras(idx, proxy, "");
    }

    private void pollClipboard() {
        long now = SystemClock.uptimeMillis();
        if (now - lastClipboardCheck < 800) return;
        lastClipboardCheck = now;
        try {
            String text = readClipboardText();
            if (text.length() < 16) return;
            if (googleCallback != null) {
                handleGoogleClipboard(text);
                return;
            }
            if (text.equals(lastClipboard)) return;
            if (looksLikeGoogleJson(text)) {
                lastClipboard = text;
                String token = extractGoogleToken(text);
                if (token.isEmpty()) return;
                for (Snapshot.BotInfo b : snap.bots) {
                    if (b.token.equals(token)) return;
                }
                addClipboardBot(token);
                toast("Google token detected from clipboard");
                reload();
                return;
            }
            if (!text.contains("|")) return;
            lastClipboard = text;
            if (!NativeBridge.validateToken(text)) return;
            for (Snapshot.BotInfo b : snap.bots) {
                if (b.token.equals(text)) return;
            }
            addClipboardBot(text);
            toast("Token detected from clipboard");
            reload();
        } catch (Exception ignored) {}
    }

    private void handleGoogleClipboard(String text) {
        if (googleCheckBusy || text.equals(lastGoogleClip)) return;
        String token = extractGoogleToken(text);
        if (!token.isEmpty()) {
            lastGoogleClip = text;
            deliverGoogleToken(token);
            return;
        }
        if (looksLikeGoogleJson(text)) {
            lastGoogleClip = text;
            String msg = jsonField(text, "message");
            if (msg.isEmpty()) msg = jsonField(text, "status");
            if (googleCallback != null) {
                googleCallback.onMessage("Google login failed: " + (msg.isEmpty() ? "no token returned" : msg), true);
            }
            return;
        }
        String url = firstUrl(text);
        if (url.isEmpty() || !url.contains("growtopiagame.com")) return;
        lastGoogleClip = text;
        googleCheckBusy = true;
        final String rid = pendingGoogleRid;
        final String wk = pendingGoogleWk;
        if (googleCallback != null) googleCallback.onMessage("Checking Google login result...", false);
        new Thread(() -> {
            String json = "";
            try {
                json = NativeBridge.fetchGoogleValidate(url, rid, wk);
            } catch (Throwable ignored) {}
            String outToken = "";
            String err = "";
            try {
                JSONObject o = new JSONObject(json == null || json.isEmpty() ? "{}" : json);
                outToken = o.optString("token", "");
                err = o.optString("error", "");
                String message = o.optString("message", "");
                String status = o.optString("status", "");
                if (err.isEmpty() && outToken.isEmpty()) {
                    err = !message.isEmpty() ? message : (!status.isEmpty() ? status : "no token in page");
                }
            } catch (Exception e) {
                err = "invalid response";
            }
            final String ft = outToken;
            final String fe = err;
            runOnUiThread(() -> {
                googleCheckBusy = false;
                if (!ft.isEmpty()) {
                    deliverGoogleToken(ft);
                } else if (googleCallback != null) {
                    googleCallback.onMessage("Google login failed: " + fe, true);
                }
            });
        }).start();
    }

    private void deliverGoogleToken(String token) {
        GoogleLoginCallback cb = googleCallback;
        googleCallback = null;
        googleCheckBusy = false;
        BotService.keepAliveForLogin = false;
        if (cb != null) cb.onToken(token);
    }

    public void cancelGoogleLogin() {
        googleCallback = null;
        googleCheckBusy = false;
        BotService.keepAliveForLogin = false;
    }

    public void startGoogleLogin(GoogleLoginCallback cb) {
        googleCallback = cb;
        googleCheckBusy = false;
        lastGoogleClip = readClipboardText();
        BotService.keepAliveForLogin = true;
        BotService.ensure(this);
        cb.onMessage("Preparing Google login...", false);
        new Thread(() -> {
            String json = "";
            try {
                json = NativeBridge.generateGoogleLink();
            } catch (Throwable ignored) {}
            String url = "";
            String rid = "";
            String wk = "";
            String err = "";
            try {
                JSONObject o = new JSONObject(json == null || json.isEmpty() ? "{}" : json);
                url = o.optString("url", "");
                rid = o.optString("rid", "");
                wk = o.optString("wk", "");
                err = o.optString("error", "");
            } catch (Exception e) {
                err = "invalid link response";
            }
            final String fUrl = url;
            final String fRid = rid;
            final String fWk = wk;
            final String fErr = err;
            runOnUiThread(() -> {
                if (googleCallback == null) return;
                if (fUrl.isEmpty()) {
                    BotService.keepAliveForLogin = false;
                    googleCallback.onMessage("Google login error: " + (fErr.isEmpty() ? "no redirect link" : fErr), true);
                    return;
                }
                pendingGoogleRid = fRid;
                pendingGoogleWk = fWk;
                try {
                    Intent i = new Intent(Intent.ACTION_VIEW, Uri.parse(fUrl));
                    i.addCategory(Intent.CATEGORY_BROWSABLE);
                    i.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
                    startActivity(i);
                    googleCallback.onMessage(GOOGLE_HELP, false);
                } catch (Exception e) {
                    BotService.keepAliveForLogin = false;
                    googleCallback.onMessage("Google login error: no browser available", true);
                }
            });
        }).start();
    }

    @Override
    public void onBackPressed() {
        if (snap.activeCount() > 0) {
            minimizeToBackground();
        } else {
            super.onBackPressed();
        }
    }

    public void toast(String message) {
        Toast.makeText(this, message, Toast.LENGTH_SHORT).show();
    }

    public AlertDialog showDialog(String title, View content) {
        AlertDialog d = Ui.dialog(this, title, content);
        d.show();
        return d;
    }
}
