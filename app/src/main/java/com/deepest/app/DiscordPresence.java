package com.deepest.app;

import android.app.Activity;
import android.os.Handler;
import android.os.HandlerThread;
import android.util.Log;

import java.nio.charset.StandardCharsets;

/**
 * Thin wrapper around the native Discord Social SDK bridge. The SDK is optional;
 * without the AAR every call stays inert instead of crashing the app.
 */
public final class DiscordPresence {
    private static final String TAG = "DiscordPresence";
    private static final long CALLBACK_INTERVAL_MS = 1000L;
    private static final byte[] DETAILS =
            ("Application Version " + BuildConfig.VERSION_NAME).getBytes(StandardCharsets.UTF_8);

    private static volatile boolean libraryLoaded = false;
    private static volatile boolean initialized = false;
    private static volatile boolean pumping = false;
    private static volatile Handler worker = null;
    private static volatile String currentState = "Bot List [Idle]";
    private static volatile byte[] currentStateBytes = currentState.getBytes(StandardCharsets.UTF_8);

    private DiscordPresence() {}

    private static final Runnable callbackPump = new Runnable() {
        @Override public void run() {
            if (!pumping) return;
            try {
                nativeRunCallbacks();
            } catch (Throwable t) {
                Log.w(TAG, "Discord callback pump failed: " + t.getMessage());
            }
            if (pumping) {
                Handler h = worker;
                if (h != null) h.postDelayed(this, CALLBACK_INTERVAL_MS);
            }
        }
    };

    public static void initialize(Activity activity) {
        long applicationId = BuildConfig.DISCORD_APPLICATION_ID;
        if (applicationId <= 0L) return;
        if (!registerEngineActivity(activity)) return;
        Handler handler = ensureWorker();
        if (handler == null) return;

        handler.post(() -> {
            boolean available;
            try {
                available = loadLibrary() && (initialized || nativeInitialize(applicationId));
            } catch (Throwable t) {
                Log.w(TAG, "Discord initialize failed: " + t.getMessage());
                available = false;
            }
            Log.i(TAG, "Discord presence available=" + available);
            if (available) {
                initialized = true;
                startCallbackPump(handler);
                publishLocked();
            }
        });
    }

    public static void attach(Activity activity) {
        if (libraryLoaded && initialized) registerEngineActivity(activity);
    }

    public static void shutdown() {
        initialized = false;
        pumping = false;
        Handler handler = worker;
        if (handler == null) return;
        handler.removeCallbacks(callbackPump);
        handler.post(() -> {
            try {
                nativeShutdown();
            } catch (Throwable t) {
                Log.w(TAG, "Discord shutdown failed: " + t.getMessage());
            }
        });
    }

    public static void updateBotCount(int total) {
        String next = "Bot List [" + (total > 0 ? total + " Bots" : "Idle") + "]";
        if (next.equals(currentState)) return;
        currentState = next;
        currentStateBytes = next.getBytes(StandardCharsets.UTF_8);
        Handler handler = worker;
        if (handler != null && libraryLoaded && initialized) {
            handler.post(DiscordPresence::publishLocked);
        }
    }

    private static void publishLocked() {
        if (!initialized) return;
        try {
            nativeUpdateActivity(DETAILS, currentStateBytes);
        } catch (Throwable t) {
            Log.w(TAG, "Discord presence update failed: " + t.getMessage());
        }
    }

    private static void startCallbackPump(Handler handler) {
        handler.removeCallbacks(callbackPump);
        pumping = true;
        handler.postDelayed(callbackPump, CALLBACK_INTERVAL_MS);
    }

    private static boolean loadLibrary() {
        if (libraryLoaded) return true;
        try {
            System.loadLibrary("mediaext");
            libraryLoaded = true;
            return true;
        } catch (Throwable t) {
            Log.w(TAG, "Discord native bridge unavailable: " + t.getMessage());
            return false;
        }
    }

    private static boolean registerEngineActivity(Activity activity) {
        try {
            Class<?> initClass = Class.forName("com.discord.socialsdk.DiscordSocialSdkInit");
            initClass.getMethod("setEngineActivity", Activity.class).invoke(null, activity);
            return true;
        } catch (Throwable t) {
            Log.w(TAG, "Discord Social SDK is not present: " + t.getMessage());
            return false;
        }
    }

    private static Handler ensureWorker() {
        Handler existing = worker;
        if (existing != null) return existing;
        try {
            HandlerThread thread = new HandlerThread("discord-presence-callbacks");
            thread.start();
            Handler handler = new Handler(thread.getLooper());
            worker = handler;
            return handler;
        } catch (Throwable t) {
            Log.w(TAG, "Could not start Discord worker thread: " + t.getMessage());
            return null;
        }
    }

    private static native boolean nativeInitialize(long applicationId);
    private static native boolean nativeUpdateActivity(byte[] details, byte[] state);
    private static native void nativeRunCallbacks();
    private static native void nativeShutdown();
}
