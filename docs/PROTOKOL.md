# Protocol & Compatibility Notes

This document summarizes the wire protocol, login flow, world parsing, and the compatibility decisions used by the Deepest engine.

## 1. Protocol Constants

Source: `app/src/main/cpp/gt_protocol.hpp`.

| Constant | Value |
|---|---|
| `kGameVersion` | `"5.63"` |
| `kProtocol` | `229` |
| `kFHash` | `-716928004` |
| `kGamePacketSize` | `56` bytes |
| `kFlagExtended` | `0x00000008` |
| `kMsgServerHello` | `1` |
| `kMsgText` | `2` |
| `kMsgGameMessage` | `3` |
| `kMsgGamePacket` | `4` |
| `kMsgTrack` | `6` |
| `kMsgClientLogRequest` | `7` |

These constants can change with a game update. If login or connection fails after an update, check the values above and the flow in `gt_login.cpp` / `gt_protocol.cpp`.

## 2. Default Identity

`gt_protocol.hpp` defines default device identity values:

- `kDefaultRid`, `kDefaultMac`, `kDefaultWk`, `kDefaultHash`, `kDefaultHash2`
- `kDefaultFz`, `kDefaultZf`, `kDefaultPlatformId`, `kDefaultCountry`

Custom-mode bots can use their own identity in this format:

```text
email|MAC|RID|WK|hash|platform|LToken
```

GrowID mode uses username/password; Google mode uses a token/token record.

## 3. ENet and Message Framing

- Transport: UDP via ENet (`third_party/enet`, source `github.com/northXD`).
- After the ENet handshake, the exchange starts with `ServerHello`.
- `Text` and `GameMessage` carry string payloads; `GameUpdate` carries a `GameUpdatePacket`.
- `GameUpdatePacket` is 56 bytes. Main fields: `packetType`, `objectType`, `jumpCount`, `animationType`, `netId`, `targetNetId`, `flags`, `floatVariable`, `value`, float vectors, `intX`, `intY`, `extraData`.
- When the `kFlagExtended` flag is set, `extraData` follows the 56-byte header.
- `MakeTextPacket`, `MakeGameMessagePacket`, and `MakeGamePacket` build outgoing payloads.
- `IncomingPacket::Parse` parses incoming payloads.

The C++ `GameUpdatePacket` uses camelCase field names such as `floatVariable`, `intX`, `intY`, and `extraData`.

## 4. Game Packet Types

`GamePacketType` uses PascalCase names (not `PACKET_*` constants):

| Value | Name |
|---|---|
| `0x00` | `State` |
| `0x01` | `CallFunction` |
| `0x02` | `UpdateStatus` |
| `0x03` | `TileChangeRequest` |
| `0x04` | `SendMapData` |
| `0x05` | `SendTileUpdateData` |
| `0x06` | `SendTileUpdateDataMultiple` |
| `0x07` | `TileActivateRequest` |
| `0x08` | `TileApplyDamage` |
| `0x09` | `SendInventoryState` |
| `0x0A` | `ItemActivateRequest` |
| `0x0B` | `ItemActivateObjectRequest` |
| `0x0C` | `SendTileTreeState` |
| `0x0D` | `ModifyItemInventory` |
| `0x0E` | `ItemChangeObject` |
| `0x0F` | `SendLock` |
| `0x10` | `SendItemDatabaseData` |
| `0x11` | `SendParticleEffect` |
| `0x12` | `SetIconState` |
| `0x13` | `ItemEffect` |
| `0x14` | `SetCharacterState` |
| `0x15` | `PingReply` |
| `0x16` | `PingRequest` |
| `0x17` | `GotPunched` |
| `0x18` | `AppCheckResponse` |
| `0x19` | `AppIntegrityFail` |
| `0x1A` | `Disconnect` |
| `0x1B` | `BattleJoin` |
| `0x1C` | `BattleEvent` |
| `0x1D` | `UseDoor` |
| `0x1E` | `SendParental` |
| `0x1F` | `GoneFishin` |
| `0x20` | `Steam` |
| `0x21` | `PetBattle` |
| `0x22` | `Npc` |
| `0x23` | `Special` |
| `0x24` | `SendParticleEffectV2` |
| `0x25` | `ActiveArrowToItem` |
| `0x26` | `SelectTileIndex` |
| `0x27` | `SendPlayerTributeData` |
| `0x28` | `FtueSetItemToQuickInventory` |
| `0x29` | `PveNpc` |
| `0x2A` | `PvpCardBattle` |
| `0x2B` | `PveApplyPlayerDamage` |
| `0x2C` | `PveNpcPositionUpdate` |
| `0x2D` | `SetExtraMods` |
| `0x2E` | `OnStepOnTileMod` |

`ENetPacketFlags`, `VariantList`, and `Variant` are available in `gt_protocol.*`.

## 5. Login and Connection Flow

```text
Bot thread
  -> FetchServerData()          # server list
  -> ParseTokenInput()          # Google token / GrowID / custom identity
  -> LoginAndFetchToken()       # login + session token
  -> RunConnectedChain()
       -> ENet connection
       -> ServerHello
       -> gateway / redirect packet
       -> repeat redirects up to 6 legs
       -> SendJoinRequest(targetWorld)
       -> packet loop + automation
```

- `BuildGatewayPacket` and `BuildRedirectPacket` live in `gt_login.cpp`.
- The redirect chain is capped at **6 legs**.
- Auto-reconnect is enabled by default (`autoReconnect = true`), except when the bot is stopped, login is rejected, `autoDisconnect` triggers, or auto-reconnect is disabled.
- Once in a world, the bot sends ping replies for `PingRequest` and updates its state.

## 6. World Parsing

### Initial Map

`SendMapData` → `ParseMapData`:

- `tiles` (foreground), `tileBg` (background)
- `worldWidth`, `worldHeight`, `worldVersion`
- tile extras (`tileExtras`)

### Tile Updates

Handlers for `SendTileUpdateData`, `SendTileUpdateDataMultiple`, and `TileChangeRequest` update tiles and clear/refresh extras when the item changes.

### Tile Flags

Tile flags are stored as a bitmask. Important bits:

- `water` = bit `0x0400`
- `fire` = bit `0x1000`
- `ready` = bit `0x40` (internal marker from seed extra; **overloaded internal bit**)

> Do not change the meaning of bit `0x40` without updating the seed parser, snapshot, and Lua `getTile`/`checkTile`/`getExtraTile`.

`BotTileFlags` decodes:

```text
locked, area, flipped, enabled, isPublic, silenced, water, glue, burn,
painted, tileExtra, wasSpliced, willSpawnSeedToo, seed, red, green, blue
```

### Tile Extras

`ReadTileString` + `ParseTileExtraInfo` read extras for:

- **Door** — label, flags, etc.
- **Sign** — label text.
- **Lock** — owner, admin list, flags.
- **Seed** — growth, progress, ready, fruit count, last update.

For other kinds, `type` is still stored. `getExtraTile(x, y)` returns this data to Lua, and `tileLabel(x, y)` returns the label.

### Inventory

Handled from `SendInventoryState`, `ModifyItemInventory`, and `ItemChangeObject`. Inventory is stored as a map `itemId -> count`.

### Players / NetAvatar

Handled from `OnSpawn`, `OnSetPos`, `State`, `SetCharacterState`, and `OnSetBux`.

Fields already parsed:

- Position, name, world, country, gems, userId, flags, flags2
- Size, facing direction, ping
- Cosmetics: hair, shirt, pants, feet, face, hand, back, mask, necklace
- `skinColor`, `clothing` (from `OnSpawn`)

Fields that are **still placeholders** (no parser yet):

- `quickSlot`, `backpackSlot`, `selectedItem`, `punchId`, `gemsCollected`

These fields remain in `BotPlayerInfo` and the Lua NetAvatar table for API compatibility, but their values are zero/empty.

The `OnSpawn` clothing/skinColor parsing is experimental and has not been fully verified against every packet format.

### NPCs

- The `BotNpcInfo` struct and Lua `getNpc` exist.
- The `GamePacketType::Npc = 0x22` enum exists.
- **There is no complete NPC packet handler yet**, so the NPC list may be empty.
- `getNPCList` is not registered; `getAccesslist` and `getGhost` are empty-table stubs.

## 7. VariantList

`VariantList` can contain types: `Float`, `String`, `Vec2`, `Vec3`, `Unsigned`, `Signed`. It is used for structured payloads such as inventory and events. Helpers: `Deserialize`, `Get`, `ArgString`, `ArgInt`.

## 8. Compatibility Notes

Decisions made after auditing community references (Growlauncher, PowerKuy/Growpai, GENTA, nxrth, DeepInternal):

1. **Keep field names and Lua aliases** — existing scripts and user data depend on them.
2. **Do not fill placeholder fields with speculative parsers** — `quickSlot`, `backpackSlot`, `selectedItem`, `punchId`, and `gemsCollected` are left as-is until the packet format is verified.
3. **Do not add `getNPCList`** — only `getNpc` is available; `getGhost` remains a stub.
4. **Reference structure differences** — NetAvatar structs in references such as Growlauncher (`current/target`, `equip/effect`, `punchID`) differ from Deepest's internal structure (`posX/posY`, flat cosmetic fields, `punchId`). Do not align them without updating every parser and Lua function.
5. **Snapshot JSON and `bot.json`** — keys must not be renamed or removed.
6. **Debug log** — `debugMask` enables verbose logging; use it to inspect unknown packets.

## 9. Adding / Fixing a Handler

1. Add/update the type in `GamePacketType` and parsing in `gt_protocol.cpp`.
2. Handle the packet in the `bot_engine.cpp` packet loop (near `State`, `SendInventoryState`, etc.).
3. Update `BotRuntime` state under the lock.
4. Expose it to the snapshot (`BuildSnapshot` in `jni_bridge.cpp` + `Snapshot.java`) if the UI needs it.
5. Expose it to Lua (`BotLuaXxx` + registration in `RegisterBotLua`).
6. Test with `adb logcat -s Deepest` and DebugScreen.

Implementation references: `gt_protocol.hpp/.cpp`, `gt_login.cpp`, `bot_engine.cpp`.
