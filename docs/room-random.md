# Per-round random owned loadouts

[简体中文](room-random.zh-CN.md) · [Back to the feature index](../README.md)

Add `!rand` or `!random` (case-insensitive) as a standalone word in a room title to assign every human player a new unit or 4-unit deck from **their own hangar** at the start of every round—without leaving or recreating the room.

- **Server owner configures:** the server's `WorldServer.ini` path under **`每局随机机体 · 对战服务端`** (Per-round random loadouts · Battle Server) on each BattleServer.
- **Players receive:** **`每局随机机体 · 客户端`** (`room_random_client`) via the server owner's client package or update, with no settings to configure.

| Component | Installed on | Role |
|---|---|---|
| `room_random` | Every BattleServer | Reads each human's eligible hangar units and picks round loadouts |
| `room_random_client` | Every participating client | Syncs each round's unit/deck before sortie and preserves skill-part identity |

Both sides are required. Removing `!rand` / `!random` from the room title immediately restores normal sortie selection on the next round.

## Room-title commands

Combine `!rand` freely with AI commands such as `!ai !rand`, `!ai3 lv4 !rand`, `!rand !ai e2 a1 lv4`, or `!ai coop !rand`. Keep AI arguments right after `!ai` and **before** `!rand` (see [combined commands](room-commands.md)). AI pilots continue using their own unit pools.

With [extended room titles](room-titles.md) enabled across client, Agent, and Battle servers, full titles up to 128 characters (at most 512 UTF-8 bytes) work, e.g., `Friendly practice for newcomers !ai e2 a1 lv4 !rand`. Without the title extension, the native 20-byte limit applies.

## Randomization rules

- **Single-unit modes (normal, death match, leader, missions):** Draws 1 eligible unit per round and keeps it through respawns in that round.
- **Deck modes (Grid / Tag modes 6 and 7):** Draws up to 4 distinct owned unit serials totaling **exactly 10 points** (typically C=2, B=3, A=4, S=5), such as `5+5`, `5+3+2`, `4+4+2`, `4+3+3`, `4+2+2+2`, or `3+3+2+2`. Duplicate models from different hangar copies are allowed, while the same serial cannot occupy two slots.
- **Hangar eligibility & room limits:** Room rank caps and C-only restrictions filter each player's candidates; normal ready, team, mode, and battleship checks remain active. Disabled, expired, zero-energy, training, or non-sortie units are excluded; sale-locked sortieable units can be drawn.
- **No-repeat preference:** When alternatives exist, the next round avoids repeating the previous unit model (or exact deck model set).
- **Optional unplayed-unit priority (`PreferUnplayed`):** When **`优先抽取未对战过的机体`** (Prefer units with zero battles) is enabled in Manager, single-unit modes draw from eligible models whose owned copies all have zero recorded battles before falling back to played models; 10-point deck modes prioritize all-unplayed decks first, then maximize unplayed unit count paired with played units to hit 10 points when needed, and fall back seamlessly once every eligible model has been played.
- **Real native unit costs & C-only deck pitfall:** Costs are read from actual native unit data rather than hardcoded grade letters. If any player has no eligible unit—or cannot reach **10 points** in a deck mode—**the entire match start is cancelled** cleanly. In particular, four ordinary 2-point C units total only **8 points**, so a C-only deck room fails to start unless players own variants whose native costs sum to 10.
- **No permanent hangar changes:** Drawn units keep their level, upgrades, skills, paint, emblem, experience, and serial for that round only; saved decks, `GoUserUnitNum`, inventory, and locks are never overwritten. Returning to the waiting room checks inventory instance identity so switching back to another owned unit does not falsely trigger a skill-part depleted warning.

## Settings in Mod Manager

### BattleServer (`每局随机机体 · 对战服务端`)

1. Open SDGO Mod Manager, select your BattleServer directory, and go to **`游戏功能`** (Game features).
2. Open **`每局随机机体 · 对战服务端`** (Per-round random loadouts · Battle Server) → **`设置`** (Settings).
3. Fill in **`原生服务器 INI 路径`** (Native server INI path) with the path to your `WorldServer.ini` (for example `D:\SDGO-Server\Server\WorldServer\WorldServer.ini`, or a path relative to the Mod folder). Only the INI path is saved—credentials are never copied; keep `config.ini` out of client packages.
4. Click **`保存设置`** (Save settings) and **restart the BattleServer**.

### Client (`每局随机机体 · 客户端`)

Ensure **`每局随机机体 · 客户端`** (`room_random_client`) is enabled under **`游戏功能`** (Game features) on every participating client. It has no settings to edit.

## Troubleshooting

- **Start cancels in a `!rand` room:** Check that every human has at least one sortie-ready unit matching the room's rank/C-only filter, and in Grid/Tag modes can form an exact 10-point combination (remember four 2-point C units reach only 8 points).
- **Random loadouts do not trigger:** Verify both `room_random` (on that BattleServer) and `room_random_client` (on every client) are enabled, check **`原生服务器 INI 路径`** points to the server's `WorldServer.ini`, and restart the BattleServer after saving.
- **Wrong unit or stale visual in 3D waiting room:** Make sure all clients and the BattleServer run matching framework versions.

## Technical details

- **Configuration & developer settings:** Stored in `sdgo/mods/room_random/config.ini` (`[settings]`): `DatabaseIni`, `PreferUnplayed` (`0` by default), plus developer fields (visible under **`开发者选项`**) `Driver` (`SQL Server`, 32-bit ODBC), `QueryTimeoutSeconds` (`2`, range `1`–`30`), and `MaxRowsPerPlayer` (`4096`, range `1`–`65536`).
- **Database query & DP deck enumeration:** Before native start validation, `room_random` runs one read-only parameterized hangar query for the room, computes every human's loadout plan (using dynamic programming for exact 10-point deck sets), and feeds it into the native human battle constructor across all four start paths (normal/mission, AI 11, AI 12, and 13/14). Releasing battle pilots restores original sortie data; disconnect recovery retires stale caches only after native start clears pilot records.
- **Wire synchronization (`0x06C3`, `0x0861`, `0x098B`):** After building all humans under the room lock, the server submits `0x06C3` once and queues `0x0861` full-unit records (and `0x098B` full-ship records for modes 6/7) to humans and observers. A per-room 4-bit round marker (`1`..`15`, wrapping to `1`) is carried on the wire in the high nibble of `+0x1F` of `0x06C3` and unused high route bits; post-settlement restores use round `0` (suppressing only the nested local view-1 request). `room_random_client` clears high bits before native consumers, holds start until matching round markers arrive and update tasks finish, and supplies private complete records at human construction (3D room model prioritized).
- **Skill-part UID identity check:** Returning from a random unit preserves account, inventory UID, and skill-part identity prior to profile refresh, clearing stale depletion comparisons only when switching to a different inventory UID.
- **Developer observer & CLI tools:** Developers can attach one read-only process-lifetime sink via `sdgo/battle_human_unit_observer.h` (`BEFORE`/`AFTER`/`START_ACCEPTED` events). Manual server overlay install (`BattleServer-548A891D-0046C000`, stopped):
  ```powershell
  powershell -NoProfile -ExecutionPolicy Bypass -File tools\install_room_random.ps1 -ServerRoot "D:\SDGO-Server\Server\BattleServer1" -DatabaseIni "D:\SDGO-Server\Server\WorldServer\WorldServer.ini"
  ```
  Packaged by `tools/package_room_random.py`. Native developer tests: `ctest`, `room_random_test.exe <BattleServer.exe> <GOnline.exe>`, `tests/room_random_client_runtime_test.ps1 -GameExe <GOnline.exe>`, and `tests/room_random_install_test.ps1 -NativeExe <BattleServer.exe>`.
