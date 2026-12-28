package com.deepest.app;

import android.app.Notification;
import android.app.NotificationChannel;
import android.app.NotificationManager;
import android.app.PendingIntent;
import android.app.Service;
import android.content.Context;
import android.content.Intent;
import android.content.pm.ServiceInfo;
import android.content.res.Configuration;
import android.graphics.PixelFormat;
import android.graphics.drawable.GradientDrawable;
import android.net.wifi.WifiManager;
import android.os.Build;
import android.os.Handler;
import android.os.IBinder;
import android.os.Looper;
import android.os.PowerManager;
import android.provider.Settings;
import android.util.Log;
import android.view.Gravity;
import android.view.MotionEvent;
import android.view.View;
import android.view.ViewGroup;
import android.view.WindowManager;
import android.widget.FrameLayout;
import android.widget.LinearLayout;
import android.widget.TextView;

public class BotService extends Service {
    public static final String ACTION_ENSURE = "com.deepest.app.ENSURE";
    public static final String ACTION_SHOW_OVERLAY = "com.deepest.app.SHOW_OVERLAY";
    public static final String ACTION_HIDE_OVERLAY = "com.deepest.app.HIDE_OVERLAY";
    public static final String ACTION_STOP_ALL = "com.deepest.app.STOP_ALL";
    public static volatile boolean keepAliveForLogin = false;

    private static final String CHANNEL_ID = "deepest_status";
    private static final int NOTIF_ID = 1001;

    private final Handler handler = new Handler(Looper.getMainLooper());
    private final Runnable ticker = new Runnable() {
        @Override public void run() {
            tick();
            handler.postDelayed(this, 800);
        }
    };

    private Snapshot snap = new Snapshot();
    private boolean foregroundStarted = false;
    private String lastNotifText = "";
    private PowerManager.WakeLock wakeLock;
    private WifiManager.WifiLock wifiLock;

    private WindowManager wm;
    private View overlayView;
    private LinearLayout overlayPanel;
    private LinearLayout overlayBubble;
    private LinearLayout overlayBotList;
    private TextView overlaySummary;
    private TextView overlayBadge;
    private TextView overlayDot;
    private WindowManager.LayoutParams overlayParams;
    private boolean overlayVisible = false;
    private boolean overlayCollapsed = false;

    public static void ensure(Context c) {
        startAction(c, ACTION_ENSURE);
    }

    public static void showOverlay(Context c) {
        startAction(c, ACTION_SHOW_OVERLAY);
    }

    public static void hideOverlay(Context c) {
        startAction(c, ACTION_HIDE_OVERLAY);
    }

    private static void startAction(Context c, String action) {
        try {
            Intent i = new Intent(c, BotService.class).setAction(action);
            if (Build.VERSION.SDK_INT >= 26) c.startForegroundService(i);
            else c.startService(i);
        } catch (Exception e) {
            Log.w("Deepest", "BotService start failed: " + e.getMessage());
        }
    }

    @Override
    public void onCreate() {
        super.onCreate();
        Ui.init(this);
        wm = (WindowManager) getSystemService(WINDOW_SERVICE);
        NotificationManager nm = (NotificationManager) getSystemService(NOTIFICATION_SERVICE);
        if (nm != null) {
            NotificationChannel ch = new NotificationChannel(CHANNEL_ID, "Deepest MultiBot", NotificationManager.IMPORTANCE_LOW);
            ch.setDescription("Keeps Deepest bot sessions running in the background");
            ch.setShowBadge(false);
            nm.createNotificationChannel(ch);
        }
        try {
            PowerManager pm = (PowerManager) getSystemService(POWER_SERVICE);
            if (pm != null) {
                wakeLock = pm.newWakeLock(PowerManager.PARTIAL_WAKE_LOCK, "Deepest::BotService");
                wakeLock.setReferenceCounted(false);
                wakeLock.acquire();
            }
        } catch (Exception e) {
            Log.w("Deepest", "WakeLock acquire failed", e);
        }
        try {
            WifiManager wfm = (WifiManager) getApplicationContext().getSystemService(WIFI_SERVICE);
            if (wfm != null) {
                wifiLock = wfm.createWifiLock(WifiManager.WIFI_MODE_FULL_HIGH_PERF, "Deepest::wifi");
                wifiLock.setReferenceCounted(false);
                wifiLock.acquire();
            }
        } catch (Exception e) {
            Log.w("Deepest", "WifiLock acquire failed", e);
        }
        handler.post(ticker);
    }

    @Override
    public int onStartCommand(Intent intent, int flags, int startId) {
        ensureForeground();
        String action = intent == null ? null : intent.getAction();
        if (ACTION_STOP_ALL.equals(action)) {
            NativeBridge.stopAll();
            refreshSnap();
            updateOverlay();
        } else if (ACTION_SHOW_OVERLAY.equals(action)) {
            showOverlayInternal();
        } else if (ACTION_HIDE_OVERLAY.equals(action)) {
            hideOverlayInternal();
        } else if (ACTION_ENSURE.equals(action)) {
            refreshSnap();
        }
        updateNotification(true);
        return START_STICKY;
    }

    @Override
    public void onConfigurationChanged(Configuration newConfig) {
        super.onConfigurationChanged(newConfig);
        Ui.init(this);
        if (overlayVisible) {
            int px = overlayParams != null ? overlayParams.x : Ui.dp(10);
            int py = overlayParams != null ? overlayParams.y : Ui.dp(44);
            hideOverlayInternal();
            showOverlayInternal();
            if (overlayParams != null && overlayVisible) {
                overlayParams.x = px;
                overlayParams.y = py;
                clampOverlay();
                try {
                    wm.updateViewLayout(overlayView, overlayParams);
                } catch (Exception ignored) {}
            }
        }
    }

    @Override
    public void onDestroy() {
        handler.removeCallbacks(ticker);
        hideOverlayInternal();
        if (wakeLock != null && wakeLock.isHeld()) wakeLock.release();
        if (wifiLock != null && wifiLock.isHeld()) wifiLock.release();
        super.onDestroy();
    }

    @Override
    public IBinder onBind(Intent intent) {
        return null;
    }

    private void ensureForeground() {
        Notification n = buildNotification();
        if (!foregroundStarted) {
            try {
                if (Build.VERSION.SDK_INT >= 34) {
                    startForeground(NOTIF_ID, n, ServiceInfo.FOREGROUND_SERVICE_TYPE_SPECIAL_USE);
                } else {
                    startForeground(NOTIF_ID, n);
                }
                foregroundStarted = true;
            } catch (Exception e) {
                Log.w("Deepest", "startForeground failed: " + e.getMessage());
            }
        } else {
            NotificationManager nm = (NotificationManager) getSystemService(NOTIFICATION_SERVICE);
            if (nm != null) nm.notify(NOTIF_ID, n);
        }
    }

    private PendingIntent servicePending(String action, int requestCode) {
        Intent i = new Intent(this, BotService.class).setAction(action);
        int flags = PendingIntent.FLAG_UPDATE_CURRENT | PendingIntent.FLAG_IMMUTABLE;
        if (Build.VERSION.SDK_INT >= 26) return PendingIntent.getForegroundService(this, requestCode, i, flags);
        return PendingIntent.getService(this, requestCode, i, flags);
    }

    private Notification buildNotification() {
        Intent open = new Intent(this, MainActivity.class);
        open.setFlags(Intent.FLAG_ACTIVITY_NEW_TASK | Intent.FLAG_ACTIVITY_REORDER_TO_FRONT);
        PendingIntent openPi = PendingIntent.getActivity(this, 0, open,
                PendingIntent.FLAG_UPDATE_CURRENT | PendingIntent.FLAG_IMMUTABLE);
        String text = notificationText();
        Notification.Builder b = new Notification.Builder(this, CHANNEL_ID)
                .setSmallIcon(R.drawable.ic_stat_deepest)
                .setContentTitle("Deepest MultiBot")
                .setContentText(text)
                .setOngoing(true)
                .setOnlyAlertOnce(true)
                .setContentIntent(openPi)
                .addAction(0, "Overlay", servicePending(ACTION_SHOW_OVERLAY, 2))
                .addAction(0, "Stop All", servicePending(ACTION_STOP_ALL, 3));
        return b.build();
    }

    private String notificationText() {
        int run = snap.runningCount();
        int inWorld = snap.inWorldCount();
        int active = snap.activeCount();
        if (active == 0) return keepAliveForLogin ? "Google login in progress" : "Idle - bots stay ready";
        if (run == 0) return active + " Lua script(s) active";
        return "Running " + run + "/" + snap.bots.size() + " \u00B7 In world " + inWorld;
    }

    private void refreshSnap() {
        try {
            snap = Snapshot.load();
            DiscordPresence.updateBotCount(snap.bots.size());
        } catch (Exception ignored) {}
    }

    private void tick() {
        refreshSnap();
        updateNotification(false);
        if (overlayVisible) updateOverlay();
        if (!overlayVisible && foregroundStarted && snap.activeCount() == 0 && !keepAliveForLogin) {
            try {
                stopForeground(true);
            } catch (Exception ignored) {}
            foregroundStarted = false;
            stopSelf();
        }
    }

    private void updateNotification(boolean force) {
        if (!foregroundStarted) return;
        String text = notificationText();
        if (!force && text.equals(lastNotifText)) return;
        lastNotifText = text;
        NotificationManager nm = (NotificationManager) getSystemService(NOTIFICATION_SERVICE);
        if (nm != null) nm.notify(NOTIF_ID, buildNotification());
    }

    private void showOverlayInternal() {
        if (overlayVisible) return;
        if (!Settings.canDrawOverlays(this)) {
            Log.w("Deepest", "Overlay permission not granted");
            return;
        }
        if (overlayView == null) buildOverlayViews();
        overlayParams = new WindowManager.LayoutParams(
                WindowManager.LayoutParams.WRAP_CONTENT,
                WindowManager.LayoutParams.WRAP_CONTENT,
                WindowManager.LayoutParams.TYPE_APPLICATION_OVERLAY,
                WindowManager.LayoutParams.FLAG_NOT_FOCUSABLE | WindowManager.LayoutParams.FLAG_LAYOUT_IN_SCREEN,
                PixelFormat.TRANSLUCENT);
        overlayParams.gravity = Gravity.TOP | Gravity.START;
        overlayParams.x = Ui.dp(10);
        overlayParams.y = Ui.dp(44);
        try {
            wm.addView(overlayView, overlayParams);
            overlayVisible = true;
            applyOverlayMode();
            updateOverlay();
        } catch (Exception e) {
            Log.w("Deepest", "addView overlay failed", e);
            overlayVisible = false;
        }
    }

    private void hideOverlayInternal() {
        if (overlayView != null && overlayVisible) {
            try {
                wm.removeView(overlayView);
            } catch (Exception ignored) {}
            overlayVisible = false;
            overlayView = null;
            overlayPanel = null;
            overlayBubble = null;
            overlayBotList = null;
            overlaySummary = null;
            overlayBadge = null;
            overlayDot = null;
        }
    }

    private void applyOverlayMode() {
        if (overlayPanel != null) overlayPanel.setVisibility(overlayCollapsed ? View.GONE : View.VISIBLE);
        if (overlayBubble != null) overlayBubble.setVisibility(overlayCollapsed ? View.VISIBLE : View.GONE);
        if (overlayView != null && overlayVisible) {
            try {
                wm.updateViewLayout(overlayView, overlayParams);
            } catch (Exception ignored) {}
        }
    }

    private void buildOverlayViews() {
        FrameLayout root = new FrameLayout(this);
        root.setPadding(Ui.dp(2), Ui.dp(2), Ui.dp(2), Ui.dp(2));

        overlayPanel = Ui.col(this);
        GradientDrawable panelBg = new GradientDrawable();
        panelBg.setColor(0xF2101722);
        panelBg.setCornerRadius(Ui.dp(12));
        panelBg.setStroke(Math.max(1, Ui.dp(1)), Ui.BORDER_SOFT);
        overlayPanel.setBackground(panelBg);
        overlayPanel.setPadding(Ui.dp(12), Ui.dp(10), Ui.dp(12), Ui.dp(10));
        int panelW = Math.max(Ui.dp(196), Math.min(Ui.dp(240), Math.round(Ui.widthPx() * 0.30f)));
        overlayPanel.setLayoutParams(new FrameLayout.LayoutParams(panelW, ViewGroup.LayoutParams.WRAP_CONTENT));

        LinearLayout header = Ui.row(this);
        overlayDot = Ui.text(this, "\u25CF", 11f, Ui.ACCENT_SOFT, true);
        header.addView(overlayDot);
        TextView title = Ui.bold(this, "Deepest", Ui.TEXT, 13f);
        LinearLayout.LayoutParams tlp = Ui.lp(ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        tlp.leftMargin = Ui.dp(6);
        header.addView(title, tlp);
        TextView sub = Ui.text(this, "Multi-bot", 10f, Ui.MUTED, false);
        LinearLayout.LayoutParams slp = Ui.lp(ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        slp.leftMargin = Ui.dp(6);
        header.addView(sub, slp);
        View spacer = new View(this);
        header.addView(spacer, Ui.lp(0, 1, 1f));
        TextView collapse = Ui.text(this, "\u2013", 16f, Ui.MUTED, true);
        collapse.setPadding(Ui.dp(6), 0, Ui.dp(2), 0);
        collapse.setClickable(true);
        collapse.setOnClickListener(v -> {
            overlayCollapsed = true;
            applyOverlayMode();
        });
        header.addView(collapse);
        header.setOnTouchListener(new OverlayDragListener(false));
        overlayPanel.addView(header, Ui.matchWidth());

        overlaySummary = Ui.text(this, "Idle", 10.5f, Ui.TEXT_SECONDARY, false);
        LinearLayout.LayoutParams smlp = Ui.matchWidth();
        smlp.topMargin = Ui.dp(4);
        overlaySummary.setLayoutParams(smlp);
        overlaySummary.setTypeface(android.graphics.Typeface.MONOSPACE);
        overlayPanel.addView(overlaySummary);

        overlayBotList = Ui.col(this);
        LinearLayout.LayoutParams bllp = Ui.matchWidth();
        bllp.topMargin = Ui.dp(4);
        overlayPanel.addView(overlayBotList, bllp);

        LinearLayout actions = Ui.row(this);
        LinearLayout.LayoutParams alpp = Ui.matchWidth();
        alpp.topMargin = Ui.dp(6);
        TextView open = Ui.button(this, "Open", true, false);
        open.setTextSize(11.5f);
        open.setPadding(Ui.dp(8), Ui.dp(4), Ui.dp(8), Ui.dp(4));
        open.setOnClickListener(v -> {
            hideOverlayInternal();
            Intent i = new Intent(this, MainActivity.class);
            i.setFlags(Intent.FLAG_ACTIVITY_NEW_TASK | Intent.FLAG_ACTIVITY_REORDER_TO_FRONT);
            try {
                startActivity(i);
            } catch (Exception ignored) {}
        });
        actions.addView(open, Ui.lp(0, Ui.dp(28), 1f));
        TextView stop = Ui.button(this, "Stop all", false, true);
        stop.setTextSize(11.5f);
        stop.setPadding(Ui.dp(6), Ui.dp(4), Ui.dp(6), Ui.dp(4));
        LinearLayout.LayoutParams stlp = Ui.lp(0, Ui.dp(28), 1f);
        stlp.leftMargin = Ui.dp(6);
        stop.setOnClickListener(v -> {
            NativeBridge.stopAll();
            refreshSnap();
            updateOverlay();
        });
        actions.addView(stop, stlp);
        TextView close = Ui.button(this, "X", false, false);
        close.setTextSize(11f);
        close.setPadding(Ui.dp(6), Ui.dp(4), Ui.dp(6), Ui.dp(4));
        LinearLayout.LayoutParams clp = Ui.lp(Ui.dp(32), Ui.dp(28));
        clp.leftMargin = Ui.dp(6);
        close.setOnClickListener(v -> hideOverlayInternal());
        actions.addView(close, clp);
        overlayPanel.addView(actions, alpp);

        overlayBubble = Ui.row(this);
        GradientDrawable bubbleBg = new GradientDrawable();
        bubbleBg.setColor(0xF20E3B4A);
        bubbleBg.setCornerRadius(Ui.dp(12));
        bubbleBg.setStroke(Math.max(1, Ui.dp(1)), Ui.ACCENT);
        overlayBubble.setBackground(bubbleBg);
        overlayBubble.setPadding(Ui.dp(12), Ui.dp(8), Ui.dp(12), Ui.dp(8));
        overlayBubble.setMinimumHeight(Ui.dp(42));
        TextView logo = Ui.bold(this, "D", Ui.TEXT, 15f);
        overlayBubble.addView(logo);
        overlayBadge = Ui.bold(this, "0", Ui.ACCENT_SOFT, 11f);
        LinearLayout.LayoutParams bglp = Ui.lp(ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        bglp.leftMargin = Ui.dp(6);
        overlayBubble.addView(overlayBadge, bglp);
        overlayBubble.setVisibility(View.GONE);
        overlayBubble.setOnTouchListener(new OverlayDragListener(true));
        overlayBubble.setLayoutParams(new FrameLayout.LayoutParams(ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT));

        root.addView(overlayPanel);
        root.addView(overlayBubble);
        overlayView = root;
    }

    private void updateOverlay() {
        if (!overlayVisible || overlayPanel == null) return;
        int run = snap.runningCount();
        int inWorld = snap.inWorldCount();
        int active = snap.activeCount();
        if (overlaySummary != null) overlaySummary.setText(active == 0 ? "Idle \u00B7 " + snap.bots.size() + " accounts"
                : "Running " + run + " \u00B7 in world " + inWorld);
        if (overlayDot != null) overlayDot.setTextColor(active > 0 ? Ui.SUCCESS : Ui.MUTED);
        if (overlayBadge != null) {
            overlayBadge.setText(String.valueOf(active));
            overlayBadge.setTextColor(active > 0 ? Ui.TEXT : Ui.MUTED);
        }
        if (overlayBotList != null) {
            overlayBotList.removeAllViews();
            if (snap.bots.isEmpty()) {
                overlayBotList.addView(Ui.hint(this, "No bots configured."));
            } else {
                int shown = 0;
                for (Snapshot.BotInfo b : snap.bots) {
                    if (shown >= 5) break;
                    LinearLayout row = Ui.row(this);
                    row.setPadding(0, Ui.dp(2), 0, Ui.dp(2));
                    int color = b.running ? (b.inWorld ? Ui.SUCCESS : Ui.WARN) : (b.luaRunning ? Ui.ACCENT_SOFT : Ui.MUTED);
                    TextView dot = Ui.text(this, "\u25CF", 9f, color, true);
                    row.addView(dot);
                    String name = b.name == null || b.name.isEmpty() ? "(unnamed)" : b.name;
                    TextView nameView = Ui.text(this, name, 11f, Ui.TEXT, true);
                    nameView.setMaxLines(1);
                    nameView.setEllipsize(android.text.TextUtils.TruncateAt.END);
                    LinearLayout.LayoutParams nlp = Ui.lp(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f);
                    nlp.leftMargin = Ui.dp(6);
                    row.addView(nameView, nlp);
                    String status = b.running ? (b.world == null || b.world.isEmpty() ? b.status : b.world)
                            : (b.luaRunning ? "lua" : "idle");
                    TextView st = Ui.text(this, status, 9.5f, Ui.TEXT_SECONDARY, false);
                    st.setMaxLines(1);
                    st.setEllipsize(android.text.TextUtils.TruncateAt.END);
                    row.addView(st, Ui.lp(Ui.dp(78), ViewGroup.LayoutParams.WRAP_CONTENT));
                    overlayBotList.addView(row, Ui.matchWidth());
                    ++shown;
                }
                if (snap.bots.size() > shown) {
                    overlayBotList.addView(Ui.text(this, "+" + (snap.bots.size() - shown) + " more", 9.5f, Ui.MUTED, false));
                }
            }
        }
    }

    private void clampOverlay() {
        if (overlayParams == null || overlayView == null) return;
        int vw = overlayView.getWidth();
        int vh = overlayView.getHeight();
        int maxX = Math.max(0, Ui.widthPx() - vw);
        int maxY = Math.max(0, Ui.heightPx() - vh);
        overlayParams.x = Math.max(0, Math.min(overlayParams.x, maxX));
        overlayParams.y = Math.max(0, Math.min(overlayParams.y, maxY));
    }

    private final class OverlayDragListener implements View.OnTouchListener {
        private final boolean toggleOnTap;
        private float downRawX, downRawY;
        private int startX, startY;

        OverlayDragListener(boolean toggleOnTap) {
            this.toggleOnTap = toggleOnTap;
        }

        @Override
        public boolean onTouch(View v, MotionEvent e) {
            if (overlayParams == null) return false;
            switch (e.getActionMasked()) {
                case MotionEvent.ACTION_DOWN:
                    downRawX = e.getRawX();
                    downRawY = e.getRawY();
                    startX = overlayParams.x;
                    startY = overlayParams.y;
                    return true;
                case MotionEvent.ACTION_MOVE: {
                    float dx = e.getRawX() - downRawX;
                    float dy = e.getRawY() - downRawY;
                    if (Math.abs(dx) > Ui.dp(4) || Math.abs(dy) > Ui.dp(4)) {
                        overlayParams.x = startX + (int) dx;
                        overlayParams.y = startY + (int) dy;
                        clampOverlay();
                        if (overlayView != null && overlayVisible) {
                            try {
                                wm.updateViewLayout(overlayView, overlayParams);
                            } catch (Exception ignored) {}
                        }
                    }
                    return true;
                }
                case MotionEvent.ACTION_UP: {
                    float dx = e.getRawX() - downRawX;
                    float dy = e.getRawY() - downRawY;
                    boolean moved = Math.abs(dx) > Ui.dp(4) || Math.abs(dy) > Ui.dp(4);
                    if (moved) {
                        clampOverlay();
                        if (overlayView != null && overlayVisible) {
                            try {
                                wm.updateViewLayout(overlayView, overlayParams);
                            } catch (Exception ignored) {}
                        }
                    } else if (toggleOnTap) {
                        overlayCollapsed = false;
                        applyOverlayMode();
                    }
                    return true;
                }
                default:
                    return false;
            }
        }
    }
}
