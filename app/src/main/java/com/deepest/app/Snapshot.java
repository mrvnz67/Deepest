package com.deepest.app;

import org.json.JSONArray;
import org.json.JSONObject;

import java.util.ArrayList;
import java.util.List;

public final class Snapshot {
    public static final class BotInfo {
        public long id;
        public String name = "";
        public String loginMode = "google";
        public String token = "";
        public String username = "";
        public String password = "";
        public String targetWorld = "EXIT";
        public String luaScript = "";
        public AutomationConfig automation = new AutomationConfig();
        public boolean running;
        public boolean luaRunning;
        public boolean inWorld;
        public String status = "Idle";
        public String world = "";
        public String error = "";
        public String luaStatus = "Idle";
        public int gems;
        public int ping;
        public String growId = "";
        public String playtime = "";
        public int level;
        public boolean hasPos;
        public int tileX;
        public int tileY;
        public float posX;
        public float posY;
        public int worldW;
        public int worldH;
        public int[] tiles = new int[0];
        public int bfAttempts;
        public int bfFound;
        public String bfStatus = "";
        public String bfLastFound = "";
        public List<InvItem> inventory = new ArrayList<>();
        public List<DropInfo> drops = new ArrayList<>();
        public List<String> logs = new ArrayList<>();
        public String debug = "";

        public String modeLabel() {
            if ("growid".equals(loginMode)) return "GrowID";
            if ("custom".equals(loginMode)) return "Custom";
            return "Google";
        }
    }

    public static final class InvItem {
        public int id;
        public int count;
        public String name = "";
        public boolean clothes;
        public boolean worn;
    }

    public static final class DropInfo {
        public int x;
        public int y;
        public int item;
    }

    public final List<BotInfo> bots = new ArrayList<>();
    public boolean parseOk = false;

    public int runningCount() {
        int n = 0;
        for (BotInfo b : bots) if (b.running) ++n;
        return n;
    }

    public int inWorldCount() {
        int n = 0;
        for (BotInfo b : bots) if (b.inWorld) ++n;
        return n;
    }

    public int activeCount() {
        int n = 0;
        for (BotInfo b : bots) if (b.running || b.luaRunning) ++n;
        return n;
    }

    public static Snapshot load() {
        Snapshot s = new Snapshot();
        try {
            String json = NativeBridge.snapshot();
            if (json == null || json.isEmpty()) return s;
            JSONObject root = new JSONObject(json);
            JSONArray arr = root.optJSONArray("bots");
            if (arr == null) return s;
            s.parseOk = true;
            for (int i = 0; i < arr.length(); ++i) {
                JSONObject o = arr.optJSONObject(i);
                if (o == null) continue;
                BotInfo b = new BotInfo();
                b.id = o.optLong("id", 0);
                b.name = o.optString("name", "");
                b.loginMode = o.optString("loginMode", "google");
                b.token = o.optString("token", "");
                b.username = o.optString("username", "");
                b.password = o.optString("password", "");
                b.targetWorld = o.optString("targetWorld", "EXIT");
                b.luaScript = o.optString("luaScript", "");
                b.automation = AutomationConfig.fromJson(o.optJSONObject("automation"));
                JSONObject rt = o.optJSONObject("runtime");
                if (rt != null) {
                    b.running = rt.optBoolean("running", false);
                    b.luaRunning = rt.optBoolean("luaRunning", false);
                    b.inWorld = rt.optBoolean("inWorld", false);
                    b.status = rt.optString("status", "Idle");
                    b.world = rt.optString("world", "");
                    b.error = rt.optString("error", "");
                    b.luaStatus = rt.optString("luaStatus", "Idle");
                    b.gems = rt.optInt("gems", 0);
                    b.ping = rt.optInt("ping", 0);
                    b.growId = rt.optString("growId", "");
                    b.playtime = rt.optString("playtime", "");
                    b.level = rt.optInt("level", 0);
                    b.hasPos = rt.optBoolean("hasPos", false);
                    b.tileX = rt.optInt("tileX", 0);
                    b.tileY = rt.optInt("tileY", 0);
                    b.posX = (float) rt.optDouble("posX", 0.0);
                    b.posY = (float) rt.optDouble("posY", 0.0);
                    b.worldW = rt.optInt("worldW", 0);
                    b.worldH = rt.optInt("worldH", 0);
                    b.debug = rt.optString("debug", "");
                    b.bfStatus = rt.optString("bfStatus", "");
                    b.bfAttempts = rt.optInt("bfAttempts", 0);
                    b.bfFound = rt.optInt("bfFound", 0);
                    b.bfLastFound = rt.optString("bfLastFound", "");
                    JSONArray tiles = rt.optJSONArray("tiles");
                    if (tiles != null) {
                        b.tiles = new int[tiles.length()];
                        for (int k = 0; k < tiles.length(); ++k) b.tiles[k] = tiles.optInt(k, 0);
                    }
                    JSONArray inv = rt.optJSONArray("inventory");
                    if (inv != null) {
                        for (int k = 0; k < inv.length(); ++k) {
                            JSONObject io = inv.optJSONObject(k);
                            if (io == null) continue;
                            InvItem it = new InvItem();
                            it.id = io.optInt("id", 0);
                            it.count = io.optInt("count", 0);
                            it.name = io.optString("name", "");
                            it.clothes = io.optBoolean("clothes", false);
                            it.worn = io.optBoolean("worn", false);
                            b.inventory.add(it);
                        }
                    }
                    JSONArray drops = rt.optJSONArray("drops");
                    if (drops != null) {
                        for (int k = 0; k < drops.length(); ++k) {
                            JSONObject dobj = drops.optJSONObject(k);
                            if (dobj == null) continue;
                            DropInfo d = new DropInfo();
                            d.x = dobj.optInt("x", 0);
                            d.y = dobj.optInt("y", 0);
                            d.item = dobj.optInt("item", 0);
                            b.drops.add(d);
                        }
                    }
                    JSONArray logs = rt.optJSONArray("logs");
                    if (logs != null) {
                        for (int k = 0; k < logs.length(); ++k) b.logs.add(logs.optString(k, ""));
                    }
                }
                s.bots.add(b);
            }
        } catch (Exception e) {
            try {
                java.io.File dir = new java.io.File("/data/data/com.deepest.app/files");
                java.io.FileOutputStream fos = new java.io.FileOutputStream(new java.io.File(dir, "snapshot_error.txt"));
                String err = "ERR: " + e + "\n";
                fos.write(err.getBytes("UTF-8"));
                fos.close();
            } catch (Exception ignored2) {}
        }
        return s;
    }
}
