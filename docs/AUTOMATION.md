# Automation

All automation options come from `BotAutomationConfig` (`app/src/main/cpp/multibot_manager.hpp`) and are mirrored in `AutomationConfig.java`. The UI edits a `draft` copy and sends a **diff** to native via `patchBotAutomation`, so changes from other sources are not overwritten.

The **Automation** tab has five modules: `Rotation`, `PNB`, `Move`, `BF ID`, `Spam`. Other options remain available in the bot configuration/JSON and are used by the engine.

## 1. Bot Identity (Not Automation)

| Field | Description |
|---|---|
| `name` | Bot display name in the UI |
| `loginMode` | `google`, `growid`, or custom |
| `token` | Google token / token record |
| `username`, `password` | GrowID credentials |
| `targetWorld` | World to join after login |
| `luaScript` | Lua script saved for the bot |

`setBotConfig` ignores changes while the bot is running. Stop the bot before changing its identity.

## 2. Auto Farm and Collect

| Field | Default | Description |
|---|---|---|
| `autoFarm` | `false` | Enable auto farm |
| `autoCollect` | `false` | Enable auto collect for drops |
| `antiTakeGems` | `false` | Prevent automatic gem collection |
| `fastDice` | `false` | Fast dice mode |
| `fishing` | `false` | Legacy fishing alias |
| `pathFinder` | `false` | Use pathfinding when moving |
| `put` | `true` | Place/plant items |
| `breakBlocks` | `true` | Break blocks |
| `collect` | `true` | Collect drops |
| `itemId` | `2` | Item ID used for farming |
| `punchDelayMs` | `450` | Punch delay (ms) |
| `placeDelayMs` | `400` | Place delay (ms) |
| `collectRadius` | `10` | Tile radius for auto collect |
| `collectDelayMs` | `100` | Delay between collects (ms) |
| `box[25]` | all `false` | Selected 5x5 farm area grid |

## 3. Rotation Farming

Rotation is a state machine: `INITIALIZE -> WARP -> SYNC -> CHECK_BP -> PUTBREAK / HARVEST -> PLANT -> CHECK_BP` with `RECOVERY` when the world or position is not ready. PUTBREAK targets the tile right of the player: place `rotationBlockId`, wait for the server tile update `fg == blockId`, punch 4 times with `rotationBreakDelayMs` between punches (block break hits), wait for `fg == 0`, collect, and only then place the next block after the break delay. HARVEST scans rows zigzag, requires `fg == rotationSeedId` and a present, ready tree ExtraTile (`type == 4`, `flags > 0`), moves with A*, punches once, waits for server confirmation, then collects; it switches to PUTBREAK when blocks exceed `rotationMaxBlock`. PLANT scans empty tiles whose tile below is non-empty with an even ID, places `rotationSeedId` at the tile position, and waits for `fg == seedId`. Tile actions use a single pending action with retry cap and timeout; movement trusts the queued route because the server does not echo the bot's own `State` packets. Auto-collect is always active while Rotation runs and collects all tracked drops. `rotationBreakDelayMs`, `rotationPunchDelayMs` (Place Delay), `rotationHarvestDelayMs`, and `rotationPlantDelayMs` are used by Rotation. Break, Place, Harvest, and Plant delays are clamped to 250-1000 ms in both UI and engine. Break and Place delays are measured from when the action is sent, so the configured delay matches the action-to-action interval. Rotation action delays are independent from the main `punchDelayMs`/`placeDelayMs` delays; pathfinding/movement keeps its existing pacing. `rotationHits` (unused; Rotation uses 4 break hits), `rotationPlaceDelayMs`, `rotationPnbDelayMs`, and the other remaining legacy fields are stored but unused by Rotation.

> Note: Rotation logic has not been fully tested on device yet.

| Field | Default | Description |
|---|---|---|
| `rotationEnabled` | `false` | Enable rotation |
| `rotationIntervalSec` | `60` | Cycle interval (seconds) |
| `rotationMode` | `1` | Rotation mode |
| `rotationWorld` | empty | Main world (`name\|id`) |
| `rotationStorageWorld` | empty | Storage world |
| `rotationStorageWorldSeed` | empty | Seed storage world |
| `rotationStorageWorldPack` | empty | Pack storage world |
| `rotationBlockId` | `2` | Block ID planted/broken |
| `rotationSeedId` | `3` | Seed ID |
| `rotationHits` | `3` | Hits per block |
| `rotationPlaceDelayMs` | `200` | Place delay |
| `rotationBreakDelayMs` | `100` | Delay from BreakBlock send to next PutBreak action (250-1000 ms) |
| `rotationFloatDelayMs` | `500` | Delay for floating blocks |
| `rotationStaticDelayMs` | `100` | Delay for static blocks |
| `rotationPnbDelayMs` | `100` | PNB action delay |
| `rotationPlantDelayMs` | `120` | Plant delay |
| `rotationHarvestDelayMs` | `150` | Delay after Harvest confirmed (250-1000 ms) |
| `rotationPunchDelayMs` | `120` | Place Delay: delay from PlaceBlock send before BreakBlock (legacy field name; 250-1000 ms) |
| `rotationMaxBlock` | `150` | Switch Harvest to PutBreak above this block count |
| `rotationWidth` | `1` | Scan area width |
| `rotationDirection` | `0` | Scan direction |
| `rotationHoldLimit` | `150` | Hold limit |
| `rotationDropWTW` | `false` | Drop waste-to-world |
| `rotationDropTileId` | `340` | Tile ID for drop WTW |
| `rotationDoorBlockId` | `12` | Door block ID |
| `rotationDoorDelayMs` | `1000` | Door delay |
| `rotationToDrop` | `5` | Drop threshold |
| `rotationToGet` | `100` | Get threshold |

The Rotation UI controls `rotationSeedId`; when it changes, the UI sets `rotationBlockId = seedId - 1`. A stored `rotationBlockId` is used as-is when the tree ID is unchanged.

## 4. Other Modules

### Fishing

| Field | Default | Description |
|---|---|---|
| `fishingEnabled` | `false` | Enable auto fishing |
| `fishingCastDelayMs` | `1200` | Cast delay |
| `fishingReelDelayMs` | `350` | Reel delay |

### Chemystech

| Field | Default | Description |
|---|---|---|
| `chemystechEnabled` | `false` | Enable chemystech |
| `chemystechStepDelayMs` | `500` | Delay per step |
| `chemystechMaxRounds` | `5` | Maximum rounds |

### Wolf

| Field | Default | Description |
|---|---|---|
| `wolfEnabled` | `false` | Enable auto wolf |
| `wolfAttackDelayMs` | `400` | Attack delay |
| `wolfSearchRadius` | `8` | Search radius |

### Spam

| Field | Default | Description |
|---|---|---|
| `spamEnabled` | `false` | Enable chat spam |
| `spamDelayMs` | `1500` | Delay between messages |
| `spamText1`..`spamText4` | empty | Spam texts; empty = skipped |

### BF ID

| Field | Default | Description |
|---|---|---|
| `bfIdEnabled` | `false` | Enable brute-force ID |
| `bfIdWorld` | empty | Target world |
| `bfIdWebhook` | empty | Webhook for results |
| `bfIdWordlist` | empty | ID wordlist |

### Move

| Field | Default | Description |
|---|---|---|
| `moveEnabled` | `false` | Enable auto move |
| `moveTargetX`, `moveTargetY` | `0` | Target tile |
| `moveStepDelayMs` | `150` | Delay per step |

The bot walks to the target tile using the pathfinder. Move is disabled while Rotation or BF ID is active.

## 5. Session and World Safety

| Field | Default | Description |
|---|---|---|
| `autoDisconnect` | `false` | Disconnect automatically under certain conditions |
| `autoDisconnectWhenMods` | `true` | Include moderator detection |
| `autoAcceptAccess` | `false` | Accept access requests automatically |
| `autoLeave` | `false` | Leave the world automatically |
| `autoReconnect` | `true` | Reconnect automatically after a disconnect |
| `debugMask` | `0` | Debug log category bitmask |

## 6. Automation Diff

The UI does not send the whole configuration. Flow:

1. `AutomationScreen` copies a `draft` from the selected bot.
2. Each widget change mutates `draft`.
3. `push()` calls `patchAutomationDiff(idx, baseDraft, draft)`.
4. Native applies only the changed fields.

This keeps changes made by Lua, the database, or other screens from being overwritten by a stale draft.

## 7. Behavior Notes

- Automation runs in the bot thread tick once the world is ready; it depends on `hasPos` and world state.
- Fields that are not implemented yet are still stored to stay compatible with old configurations.
- Do not rename JSON keys or `bot.json` fields; old user data depends on them.
- To add a new option, follow the recipe in [ARSITEKTUR.md](ARSITEKTUR.md#adding-an-automation-option).

Full field reference: `app/src/main/cpp/multibot_manager.hpp` (`BotAutomationConfig`) and `app/src/main/java/com/deepest/app/AutomationConfig.java`.
