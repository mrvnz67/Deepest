# Lua API

Deepest embeds **Lua 5.4** for per-bot scripting. A script runs on a Lua thread separate from the bot thread. All network actions are sent through a queue to the bot thread; scripts **must not** access ENet directly.

## 1. Running Scripts

- Use the **Executor** tab in the UI, or `setBotLuaScript` to save a script and `runBotLua` to run it.
- `stopBotLua` stops the script.
- One script runs per bot; additional threads can be created with `runThread`.
- Standard Lua 5.4 libraries are available (`luaL_openlibs`): `string`, `table`, `math`, `os`, `io`, `coroutine`, etc. Use `io`/`os` carefully on Android.

## 2. Important Rules

| Rule | Reason |
|---|---|
| Use `log(...)` / `print(...)` for output | Output appears in the Logs tab |
| Use `sleep(ms)` to wait | `sleep` keeps pumping callbacks; `ms` is capped at 10000 |
| Send data through `sendText`, `sendPacket`, `sendPacketRaw`, `sendVarlist` | Queued to the bot thread |
| Stop is checked automatically | A Lua hook aborts the script on `stopBotLua` |
| Avoid long blocking work | The Lua thread belongs to the bot; long loops slow down events |

## 3. Data Structures

### 3.1 NetAvatar (`getLocal`, `getPlayers`, `getPlayerByNetID`)

| Field | Type | Description |
|---|---|---|
| `name`, `world`, `country` | string | Player identity |
| `netid` / `netId` | integer | Network ID |
| `userid` / `userID` | integer | User ID |
| `gems`, `ping` | integer | Gems and ping |
| `pos_x`, `pos_y` | number | World position (tile units, float) |
| `tile_x`, `tile_y` | integer | Tile position (floor) |
| `x`, `y` | number | Position aliases |
| `pos` | table `{x, y}` | Tile position |
| `size_x`, `size_y` | number | Avatar size |
| `facing_left` / `facing` | boolean | Facing direction |
| `flags`, `flags2` | integer | Avatar flags |
| `hair`, `shirt`, `pants`, `feet`, `face`, `hand`, `back`, `mask`, `necklace` | integer | Cosmetic item IDs |
| `skinColor` | table `{x, y, z, w}` | Skin color |
| `quickSlot` | table `{x, y, z, w}` | **Placeholder** (not populated by parser yet) |
| `backpackSlot`, `selectedItem` | integer | **Placeholder** |
| `punchId`, `gemsCollected` | integer | **Placeholder** |

`getLocal()` returns the bot's own avatar (name, gems, ping, position); `getPlayers()` returns an array of all known players; `getPlayerByNetID(netid)` returns one player or `nil`.

### 3.2 Tiles (`getTile`, `getTiles`, `checkTile`)

| Field | Type | Description |
|---|---|---|
| `fg` / `foreground` / `item` | integer | Foreground item ID |
| `bg` / `background` | integer | Background item ID |
| `x`, `y`, `pos_x`, `pos_y` | integer | Tile coordinates |
| `pos` | table `{x, y}` | Tile coordinates |
| `flags` | integer | Tile bit flags |
| `water`, `fire`, `ready` | boolean | Flags (`ready` = bit `0x40`) |
| `isCollideable`, `collisionType` | boolean, integer | From `ItemDb` |
| `getFlags()` | function | Returns a table of tile flags |

`getTile(x, y)` returns a tile table; `getTile()` with no arguments returns an array of foreground IDs for the whole world. `getTiles()` returns all non-empty tiles. `checkTile(x, y)` returns `nil` if out of bounds; otherwise it contains the fields above plus `foreground`, `background`, `parent`, `flag`, `flags`, `label` (empty string), and `getFlags()`.

### 3.3 Tile Extra (`getExtraTile`, `tileLabel`)

`getExtraTile(x, y)` returns a table:

| Field | Description |
|---|---|
| `x`, `y`, `valid` | Coordinates and validity |
| `type` | Extra type (Door, Sign, Lock, Seed, etc.) |
| `flags`, `ready` | Flags and ready state |
| `progress`, `growth` | Growth progress (seed) |
| `owner`, `volume`, `lastUpdate`, `fruitCount` | Extra metadata |
| `label` | Text on Sign/Door/Lock |
| `adminList` | Admin map for Lock |
| `padding1` | Additional data |

`tileLabel(x, y)` returns the tile label string.

### 3.4 Inventory (`getInventory`, `getItemCount`)

`getInventory()` returns an array of items:

```lua
{ id = 123, count = 5, amount = 5, slot = 0 }
```

`getItemCount(id)` returns the item count.

### 3.5 Objects / Drops (`getObjects`, `getWorldObject`)

`getObjects()` returns an array of drops:

```lua
{ id = 123, oid = 456, pos_x = 10, pos_y = 5, count = 1, amount = 1, flags = 0, pos = {x=10, y=5} }
```

`getWorldObject` returns `oid`, `id`, `amount`, `flags`, and `pos`.

### 3.6 NPC (`getNpc`)

`getNpc()` returns an array of NPCs with fields: `id`, `type`, `lastUpdate`, `velocity`, `currentX`, `currentY`, `targetX`, `targetY`.

> Note: NPC packets are not fully handled yet, so this table may be empty. `getNPCList` is not available; `getGhost`/`GetGhost` return empty tables (stubs).

### 3.7 Item Info

| Function | Result |
|---|---|
| `getItemByID(id)` | Full item info table (see below) or `nil` |
| `getItemByName(name)` | ID of the first matching item |
| `itemName(id)` | Item name |
| `itemId(name)` | Item ID |
| `itemSearch(query)` | Item search results |
| `getItemInfo(id)` | Summary: `id`, `name`, `description`, `item_type`, `type`, `growth`, `growTime`, `rarity`, `size`, `maxAmount`, `collisionType`, `collisionName`, `material`, `visualEffect`, `texture`, `texture_2` (placeholder), `flags`, `texturePos{x,y}`, `clothType`, `blockType`, `actionType`, `hitSoundType` (placeholder `0`) |
| `isSolid(id)` | Boolean whether the item is solid |

`getItemByID` also includes fields such as `typeName`, `materialName`, `textureHash`, `cookingTime`, `coordX`, `coordY`, `textureType`, `stripey`, `health`, `resetTime`, `clothingType`, `clothingName`, `extraFile`, `animationTime`, `ingredient`, `fxFlag`, `consumable`, `clothes`, `foreground`, and `growth`.

## 4. Function Reference

Functions are available in camelCase and PascalCase (for example `getTile` / `GetTile`). The list below uses the primary names.

### 4.1 Logging and UI

| Function | Description |
|---|---|
| `print`, `printT` / `Log`, `log`, `doLog`, `logToConsole`, `botLog` | Write to the bot log |
| `toast`, `doToast` | Toast (logged to the bot log) |
| `MessageBox(title, content)` / `messageBox` | Show a message (logged to the bot log) |
| `getCachePath()` | App cache path |

### 4.2 Networking and Actions

| Function | Description |
|---|---|
| `sendText(text)` / `sendPacket(text)` | Send a text packet (queued) |
| `sendPacketRaw(table)` | Send a raw `GameUpdatePacket` |
| `sendVariant(table)` / `sendVarlist` | Send a VariantList |
| `say(text)` | Send chat |
| `warpTo(world)` / `botWarp` | Warp to a world |
| `dropItem(id, count)` | Drop an item |
| `trashItem(id, count)` | Trash an item |
| `respawn()` | Respawn |
| `requestCollect(oid)` | Request object collection |
| `requestTileChange(x, y, item)` / `TileChangeRequest` | Send TileChangeRequest |
| `entranceCheck()` | Check entrance |
| `acceptAccess()` | Accept access (pending dialog) |

### 4.3 Position and Camera

| Function | Description |
|---|---|
| `getPos()` | Two values: position X, Y (tile units) |
| `getScreenSize()` | Screen size |
| `getCamera()` / `setCamera(...)` | Get / set camera |
| `worldToScreen(x, y)` | Convert world position to screen |
| `getTouchAtWorldPos`, `getTouchAtScreenPos` | Get touch at a position |

### 4.4 World and Tiles

| Function | Description |
|---|---|
| `getWorld()` | World info |
| `getTile`, `getTiles`, `checkTile` | Read tile data |
| `getExtraTile`, `tileLabel` | Read tile extras and labels |
| `setTile(x, y, id)` | Change a tile locally (client side) |
| `scanWorld()` | Scan the world |
| `findItem(id)` | Find an item in the world |
| `arrowToItem(oid)` | Point the arrow at an object |
| `exportWorld()` | Export world data |
| `isSolid(id)` | Check whether an item is solid |

### 4.5 Players, Objects, NPCs, Inventory

| Function | Description |
|---|---|
| `getPlayerlist` / `getPlayers` / `GetPlayers` | All players |
| `getPlayerByNetID(netid)` | Player by net ID |
| `getPlayerNameByNetId(netid)` | Player name by net ID |
| `getObjects` / `GetObjects` | All drops |
| `getWorldObject` | Drops (compact format) |
| `getNpc` | NPC list |
| `getInventory` | Inventory |
| `getItemCount(id)` | Item count |
| `getAccesslist` | Empty table (stub) |
| `getGhost` / `GetGhost` | Empty table (stub) |
| `getPing` | Bot ping |
| `getBotCount` | Number of bots |
| `getBotInfo` / `getInfo` | Bot info |

### 4.6 Pathfinding

| Function | Description |
|---|---|
| `PathFind(x, y)` / `pathFind` / `FindPath` / `findPath` | Find a path to the target tile and request bot movement; returns an array of `{x, y}` |
| `CheckPath(x, y)` / `checkPath` | Check whether a path to the target exists (boolean) |

### 4.7 Callbacks and Hooks

| Function | Description |
|---|---|
| `AddCallback(name, event, fn)` / `addCallback` | Register a named callback for an event |
| `AddHook(event, name, fn)` / `addHook` | Register a hook; `name` is optional (defaults to the event) |
| `RemoveCallback(name)` / `RemoveHook` / `removeHook` | Remove a callback by name |
| `RemoveCallbacks()` / `removeCallbacks` | Remove all callbacks |
| `onPacket(fn)` / `ChangeHook` | Packet hook (legacy) |

Recognized events: `OnPacket` / `OnTextPacket`, `OnVarlist`, `OnRender`, `OnJoinWorld`, `OnUpdate`, `OnRawPacket`, `OnIncomingRawPacket`.

Example:

```lua
addHook("OnJoinWorld", "join", function(world)
    log("Join world: " .. tostring(world))
end)

addCallback("chat", "OnPacket", function(pkt)
    if pkt.type == 2 then
        log("Text: " .. tostring(pkt.text))
    end
end)

addHook("OnUpdate", "tick", function()
    -- called periodically
end)
```

### 4.8 Threads

| Function | Description |
|---|---|
| `runThread(fn)` / `RunThread` | Run a function on a new Lua thread; returns an ID |
| `killThread(id)` | Stop a thread |
| `killAllThreads()` / `killAllThread` | Stop all threads |
| `getThreadsID()` | Active thread IDs |

Example:

```lua
runThread(function()
    while true do
        log("thread running")
        sleep(1000)
    end
end)
```

### 4.9 HTTP, Webhooks, Proxy

| Function | Description |
|---|---|
| `makeRequest(url, method?, body?)` | HTTP request; returns `{status, body}` or `nil` on failure |
| `sendWebhook(url, content)` | POST JSON `{"content": ...}`; boolean success |
| `SendWebhook(url, rawJson)` | POST a raw body; boolean success |
| `setProxy(proxy)` | Set the global HTTP proxy (string; `nil`/empty clears it) |
| `getProxy()` | Get the global proxy or `nil` |

Example:

```lua
local res = makeRequest("https://example.com/api", "GET")
if res then log("status=" .. res.status) end

sendWebhook("https://discord.com/api/webhooks/xxx/yyy", "Hello from Deepest!")
```

### 4.10 Device Identity

| Function | Description |
|---|---|
| `getMac`, `setMac`, `randomMac` | Identity MAC address |
| `getGid`, `setGid`, `randomGid` | GID |
| `getRid`, `setRid`, `randomRid` | RID |

### 4.11 Utilities

| Function | Description |
|---|---|
| `sleep(ms)` | Sleep while pumping callbacks (max 10000 ms) |
| `hash32(str)` / `hash64(str)` | Hash a string |
| `getCurrentTimeInternal()` | Internal time |
| `toggleCheat(name, on?)` | Toggle an internal cheat |
| `getCheat(name)` | Cheat state |
| `cantTakeGems(on)` | Set the anti-take gems flag |
| `cantTakeItem(on)` | Set the anti-take item flag |
| `EditToggle(...)` | Toggle internal edit mode |

Stubs that return `nil`: `getDiscordID`, `getSignal`.

## 5. Example Scripts

### 5.1 Bot Info

```lua
local me = getLocal()
local world = getWorld()
log(string.format("Bot=%s world=%s tile=(%d,%d) gems=%d ping=%d",
    tostring(me.name), tostring(me.world), me.tile_x, me.tile_y, me.gems, me.ping))
```

### 5.2 Find a Tile and Walk There

```lua
for _, t in pairs(getTiles()) do
    if t.fg == 1234 then
        log(string.format("Found at %d,%d", t.x, t.y))
        pathFind(t.x, t.y)
        break
    end
end
```

### 5.3 Auto Collect the Nearest Object

```lua
addHook("OnUpdate", "collector", function()
    local me = getLocal()
    for _, o in pairs(getObjects()) do
        local d = math.abs(o.pos.x - me.tile_x) + math.abs(o.pos.y - me.tile_y)
        if d <= 1 then
            requestCollect(o.oid)
            break
        end
    end
end)
```

### 5.4 Loop with Safe Stop

```lua
runThread(function()
    while true do
        log("tick")
        sleep(2000)  -- stops automatically on stopBotLua
    end
end)
```

## 6. Compatibility Notes

- Global names and aliases must not be removed or renamed; existing user scripts depend on them.
- Callbacks are stored in the Lua registry (`DeepInternalCallbacks`) and pumped by the bot thread / Lua thread.
- `sendPacketRaw` accepts a `GameUpdatePacket` field table (see `BotLuaParseGamePacketTable` in `bot_engine.cpp`).
- Additional Lua threads use a new Lua state and `RegisterBotLua`, with their own stop hook.

See the full implementation: `RegisterBotLua` in `app/src/main/cpp/bot_engine.cpp`.
