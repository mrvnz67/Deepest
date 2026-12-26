package com.deepest.app;

import org.json.JSONObject;

public final class AutomationConfig {
    public boolean autoFarm = false;
    public boolean autoCollect = false;
    public boolean antiTakeGems = false;
    public boolean fastDice = false;
    public boolean fishing = false;
    public boolean pathFinder = false;
    public boolean put = true;
    public boolean breakBlocks = true;
    public boolean collect = true;
    public int itemId = 2;
    public int punchDelayMs = 450;
    public int placeDelayMs = 400;
    public int collectRadius = 10;
    public int collectDelayMs = 100;
    public boolean[] box = new boolean[25];

    public boolean rotationEnabled = false;
    public int rotationIntervalSec = 60;
    public int rotationMode = 1;
    public String rotationWorld = "";
    public String rotationStorageWorld = "";
    public String rotationStorageWorldSeed = "";
    public String rotationStorageWorldPack = "";
    public int rotationBlockId = 2;
    public int rotationSeedId = 3;
    public int rotationHits = 3;
    public int rotationPlaceDelayMs = 200;
    public int rotationBreakDelayMs = 100;
    public int rotationFloatDelayMs = 500;
    public int rotationStaticDelayMs = 100;
    public int rotationPnbDelayMs = 100;
    public int rotationPlantDelayMs = 120;
    public int rotationHarvestDelayMs = 150;
    public int rotationPunchDelayMs = 120;
    public int rotationMaxBlock = 150;
    public int rotationWidth = 1;
    public int rotationDirection = 0;
    public int rotationHoldLimit = 150;
    public boolean rotationDropWTW = false;
    public int rotationDropTileId = 340;
    public int rotationDoorBlockId = 12;
    public int rotationDoorDelayMs = 1000;
    public int rotationToDrop = 5;
    public int rotationToGet = 100;
    public boolean fishingEnabled = false;
    public int fishingCastDelayMs = 1200;
    public int fishingReelDelayMs = 350;
    public boolean chemystechEnabled = false;
    public int chemystechStepDelayMs = 500;
    public int chemystechMaxRounds = 5;
    public boolean wolfEnabled = false;
    public int wolfAttackDelayMs = 400;
    public int wolfSearchRadius = 8;

    public boolean autoDisconnect = false;
    public boolean autoDisconnectWhenMods = true;
    public boolean autoAcceptAccess = false;
    public boolean autoLeave = false;
    public int debugMask = 0;
    public boolean autoReconnect = true;

    public boolean spamEnabled = false;
    public int spamDelayMs = 1500;
    public String spamText1 = "";
    public String spamText2 = "";
    public String spamText3 = "";
    public String spamText4 = "";

    public boolean bfIdEnabled = false;
    public String bfIdWorld = "";
    public String bfIdWebhook = "";
    public String bfIdWordlist = "";

    public boolean moveEnabled = false;
    public int moveTargetX = 0;
    public int moveTargetY = 0;
    public int moveStepDelayMs = 150;

    public static AutomationConfig fromJson(JSONObject o) {
        AutomationConfig a = new AutomationConfig();
        if (o == null) return a;
        a.autoFarm = o.optBoolean("autoFarm", a.autoFarm);
        a.autoCollect = o.optBoolean("autoCollect", a.autoCollect);
        a.antiTakeGems = o.optBoolean("antiTakeGems", a.antiTakeGems);
        a.fastDice = o.optBoolean("fastDice", a.fastDice);
        a.fishing = o.optBoolean("fishing", a.fishing);
        a.pathFinder = o.optBoolean("pathFinder", a.pathFinder);
        a.put = o.optBoolean("put", a.put);
        a.breakBlocks = o.optBoolean("breakBlocks", a.breakBlocks);
        a.collect = o.optBoolean("collect", a.collect);
        a.itemId = o.optInt("itemId", a.itemId);
        a.punchDelayMs = o.optInt("punchDelayMs", a.punchDelayMs);
        a.placeDelayMs = o.optInt("placeDelayMs", a.placeDelayMs);
        a.collectRadius = o.optInt("collectRadius", a.collectRadius);
        a.collectDelayMs = o.optInt("collectDelayMs", a.collectDelayMs);
        String boxStr = o.optString("box", "");
        if (!boxStr.isEmpty()) {
            String[] parts = boxStr.split(",");
            for (int i = 0; i < 25 && i < parts.length; ++i) {
                a.box[i] = parts[i].trim().equals("1") || parts[i].trim().equals("true");
            }
        }
        a.rotationEnabled = o.optBoolean("rotationEnabled", a.rotationEnabled);
        a.rotationIntervalSec = o.optInt("rotationIntervalSec", a.rotationIntervalSec);
        a.rotationMode = o.optInt("rotationMode", a.rotationMode);
        a.rotationWorld = o.optString("rotationWorld", a.rotationWorld);
        a.rotationStorageWorld = o.optString("rotationStorageWorld", a.rotationStorageWorld);
        a.rotationStorageWorldSeed = o.optString("rotationStorageWorldSeed", a.rotationStorageWorldSeed);
        a.rotationStorageWorldPack = o.optString("rotationStorageWorldPack", a.rotationStorageWorldPack);
        a.rotationBlockId = o.optInt("rotationBlockId", a.rotationBlockId);
        a.rotationSeedId = o.optInt("rotationSeedId", a.rotationSeedId);
        a.rotationHits = o.optInt("rotationHits", a.rotationHits);
        a.rotationPlaceDelayMs = o.optInt("rotationPlaceDelayMs", a.rotationPlaceDelayMs);
        a.rotationBreakDelayMs = o.optInt("rotationBreakDelayMs", a.rotationBreakDelayMs);
        a.rotationFloatDelayMs = o.optInt("rotationFloatDelayMs", a.rotationFloatDelayMs);
        a.rotationStaticDelayMs = o.optInt("rotationStaticDelayMs", a.rotationStaticDelayMs);
        a.rotationPnbDelayMs = o.optInt("rotationPnbDelayMs", a.rotationPnbDelayMs);
        a.rotationPlantDelayMs = o.optInt("rotationPlantDelayMs", a.rotationPlantDelayMs);
        a.rotationHarvestDelayMs = o.optInt("rotationHarvestDelayMs", a.rotationHarvestDelayMs);
        a.rotationPunchDelayMs = o.optInt("rotationPunchDelayMs", a.rotationPunchDelayMs);
        a.rotationMaxBlock = o.optInt("rotationMaxBlock", a.rotationMaxBlock);
        a.rotationWidth = o.optInt("rotationWidth", a.rotationWidth);
        a.rotationDirection = o.optInt("rotationDirection", a.rotationDirection);
        a.rotationHoldLimit = o.optInt("rotationHoldLimit", a.rotationHoldLimit);
        a.rotationDropWTW = o.optBoolean("rotationDropWTW", a.rotationDropWTW);
        a.rotationDropTileId = o.optInt("rotationDropTileId", a.rotationDropTileId);
        a.rotationDoorBlockId = o.optInt("rotationDoorBlockId", a.rotationDoorBlockId);
        a.rotationDoorDelayMs = o.optInt("rotationDoorDelayMs", a.rotationDoorDelayMs);
        a.rotationToDrop = o.optInt("rotationToDrop", a.rotationToDrop);
        a.rotationToGet = o.optInt("rotationToGet", a.rotationToGet);
        a.fishingEnabled = o.optBoolean("fishingEnabled", a.fishingEnabled);
        a.fishingCastDelayMs = o.optInt("fishingCastDelayMs", a.fishingCastDelayMs);
        a.fishingReelDelayMs = o.optInt("fishingReelDelayMs", a.fishingReelDelayMs);
        a.chemystechEnabled = o.optBoolean("chemystechEnabled", a.chemystechEnabled);
        a.chemystechStepDelayMs = o.optInt("chemystechStepDelayMs", a.chemystechStepDelayMs);
        a.chemystechMaxRounds = o.optInt("chemystechMaxRounds", a.chemystechMaxRounds);
        a.wolfEnabled = o.optBoolean("wolfEnabled", a.wolfEnabled);
        a.wolfAttackDelayMs = o.optInt("wolfAttackDelayMs", a.wolfAttackDelayMs);
        a.wolfSearchRadius = o.optInt("wolfSearchRadius", a.wolfSearchRadius);
        a.autoDisconnect = o.optBoolean("autoDisconnect", a.autoDisconnect);
        a.autoDisconnectWhenMods = o.optBoolean("autoDisconnectWhenMods", a.autoDisconnectWhenMods);
        a.autoAcceptAccess = o.optBoolean("autoAcceptAccess", a.autoAcceptAccess);
        a.autoLeave = o.optBoolean("autoLeave", a.autoLeave);
        a.debugMask = o.optInt("debugMask", a.debugMask);
        a.autoReconnect = o.optBoolean("autoReconnect", a.autoReconnect);
        a.spamEnabled = o.optBoolean("spamEnabled", a.spamEnabled);
        a.spamDelayMs = o.optInt("spamDelayMs", a.spamDelayMs);
        a.spamText1 = o.optString("spamText1", a.spamText1);
        a.spamText2 = o.optString("spamText2", a.spamText2);
        a.spamText3 = o.optString("spamText3", a.spamText3);
        a.spamText4 = o.optString("spamText4", a.spamText4);
        a.bfIdEnabled = o.optBoolean("bfIdEnabled", a.bfIdEnabled);
        a.bfIdWorld = o.optString("bfIdWorld", a.bfIdWorld);
        a.bfIdWebhook = o.optString("bfIdWebhook", a.bfIdWebhook);
        a.bfIdWordlist = o.optString("bfIdWordlist", a.bfIdWordlist);
        a.moveEnabled = o.optBoolean("moveEnabled", a.moveEnabled);
        a.moveTargetX = o.optInt("moveTargetX", a.moveTargetX);
        a.moveTargetY = o.optInt("moveTargetY", a.moveTargetY);
        a.moveStepDelayMs = o.optInt("moveStepDelayMs", a.moveStepDelayMs);
        return a;
    }

    public JSONObject toJson() {
        JSONObject o = new JSONObject();
        try {
            StringBuilder boxStr = new StringBuilder();
            for (int i = 0; i < 25; ++i) {
                if (i > 0) boxStr.append(',');
                boxStr.append(box[i] ? '1' : '0');
            }
            o.put("autoFarm", autoFarm);
            o.put("autoCollect", autoCollect);
            o.put("antiTakeGems", antiTakeGems);
            o.put("fastDice", fastDice);
            o.put("fishing", fishing);
            o.put("pathFinder", pathFinder);
            o.put("put", put);
            o.put("breakBlocks", breakBlocks);
            o.put("collect", collect);
            o.put("itemId", itemId);
            o.put("punchDelayMs", punchDelayMs);
            o.put("placeDelayMs", placeDelayMs);
            o.put("collectRadius", collectRadius);
            o.put("collectDelayMs", collectDelayMs);
            o.put("box", boxStr.toString());
            o.put("rotationEnabled", rotationEnabled);
            o.put("rotationIntervalSec", rotationIntervalSec);
            o.put("rotationMode", rotationMode);
            o.put("rotationWorld", rotationWorld);
            o.put("rotationStorageWorld", rotationStorageWorld);
            o.put("rotationStorageWorldSeed", rotationStorageWorldSeed);
            o.put("rotationStorageWorldPack", rotationStorageWorldPack);
            o.put("rotationBlockId", rotationBlockId);
            o.put("rotationSeedId", rotationSeedId);
            o.put("rotationHits", rotationHits);
            o.put("rotationPlaceDelayMs", rotationPlaceDelayMs);
            o.put("rotationBreakDelayMs", rotationBreakDelayMs);
            o.put("rotationFloatDelayMs", rotationFloatDelayMs);
            o.put("rotationStaticDelayMs", rotationStaticDelayMs);
            o.put("rotationPnbDelayMs", rotationPnbDelayMs);
            o.put("rotationPlantDelayMs", rotationPlantDelayMs);
            o.put("rotationHarvestDelayMs", rotationHarvestDelayMs);
            o.put("rotationPunchDelayMs", rotationPunchDelayMs);
            o.put("rotationMaxBlock", rotationMaxBlock);
            o.put("rotationWidth", rotationWidth);
            o.put("rotationDirection", rotationDirection);
            o.put("rotationHoldLimit", rotationHoldLimit);
            o.put("rotationDropWTW", rotationDropWTW);
            o.put("rotationDropTileId", rotationDropTileId);
            o.put("rotationDoorBlockId", rotationDoorBlockId);
            o.put("rotationDoorDelayMs", rotationDoorDelayMs);
            o.put("rotationToDrop", rotationToDrop);
            o.put("rotationToGet", rotationToGet);
            o.put("fishingEnabled", fishingEnabled);
            o.put("fishingCastDelayMs", fishingCastDelayMs);
            o.put("fishingReelDelayMs", fishingReelDelayMs);
            o.put("chemystechEnabled", chemystechEnabled);
            o.put("chemystechStepDelayMs", chemystechStepDelayMs);
            o.put("chemystechMaxRounds", chemystechMaxRounds);
            o.put("wolfEnabled", wolfEnabled);
            o.put("wolfAttackDelayMs", wolfAttackDelayMs);
            o.put("wolfSearchRadius", wolfSearchRadius);
            o.put("autoDisconnect", autoDisconnect);
            o.put("autoDisconnectWhenMods", autoDisconnectWhenMods);
            o.put("autoAcceptAccess", autoAcceptAccess);
            o.put("autoLeave", autoLeave);
            o.put("debugMask", debugMask);
            o.put("autoReconnect", autoReconnect);
            o.put("spamEnabled", spamEnabled);
            o.put("spamDelayMs", spamDelayMs);
            o.put("spamText1", spamText1);
            o.put("spamText2", spamText2);
            o.put("spamText3", spamText3);
            o.put("spamText4", spamText4);
            o.put("bfIdEnabled", bfIdEnabled);
            o.put("bfIdWorld", bfIdWorld);
            o.put("bfIdWebhook", bfIdWebhook);
            o.put("bfIdWordlist", bfIdWordlist);
            o.put("moveEnabled", moveEnabled);
            o.put("moveTargetX", moveTargetX);
            o.put("moveTargetY", moveTargetY);
            o.put("moveStepDelayMs", moveStepDelayMs);
        } catch (Exception ignored) {}
        return o;
    }

    public AutomationConfig copy() {
        return fromJson(toJson());
    }
}
