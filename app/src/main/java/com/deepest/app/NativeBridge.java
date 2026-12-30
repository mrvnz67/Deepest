package com.deepest.app;

public final class NativeBridge {
    private NativeBridge() {}

    static {
        System.loadLibrary("mediaext");
    }

    public static native boolean init(String filesDir, String cacheDir);
    public static native String snapshot();
    public static native int addBot(String name, String token);
    public static native int addGrowIdBot(String name, String username, String password);
    public static native void setBotConfig(int index, String name, String loginMode, String token,
                                            String username, String password, String targetWorld);
    public static native void setBotExtras(int index, String proxy, String otpSecret);
    public static native void setProxyPool(String encoded);
    public static native void removeBot(int index);
    public static native void startBot(int index);
    public static native void stopBot(int index);
    public static native void stopAll();
    public static native void warpBot(int index, String target);
    public static native void leaveBot(int index);
    public static native void moveBot(int index, int dx, int dy);
    public static native void interactBot(int index);
    public static native void setBotAutomation(int index, String json);
    public static native void patchBotAutomation(int index, String patchJson);
    public static native void setBotLuaScript(int index, String script);
    public static native boolean runBotLua(int index, String script);
    public static native boolean runGlobalLua(String script);
    public static native void stopBotLua(int index);
    public static native boolean validateToken(String token);
    public static native String generateGoogleLink();
    public static native String fetchGoogleValidate(String url, String rid, String wk);
    public static native String saveBots();
    public static native String loadBots();
    public static native void setScreenSize(int w, int h);
    public static native void logBot(int index, String message);
    public static native void dropItem(int index, int itemId, int count);
    public static native void trashItem(int index, int itemId, int count);
    public static native void wearItem(int index, int itemId);
    public static native void unwearItem(int index, int itemId);
    public static native String itemDbQuery(String query, int offset, int limit);
    public static native void clearBotDebugLog(int index);
}
