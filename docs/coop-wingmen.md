# Co-op mission wingmen

[简体中文](coop-wingmen.zh-CN.md) · [Back to the feature index](../README.md)

Add AI pilots to your team in co-op missions. They join at mission start, fight with the game's AI battle bot AI, count toward kills and hits, and can be targeted or shot down just like real teammates.

![Mission AI wingmen](coop-wingmen-demo.webp)

- **Server owner configures:** room-command requirement, default wingman count, squad size, default pool level, and `lv1`–`lv5` pools under **`任务 AI 队友 · 对战服务端`** (Co-op mission wingmen · Battle Server).
- **Players & hosts configure:** room-title commands (host) and optional enemy targeting behavior under **`任务 AI 队友 · 客户端`** (Co-op mission wingmen · Client). Players receive `mission_ai` from the server owner's client package or update.

| Component | Installed on | Role |
|---|---|---|
| `coop_ai` | Battle servers | Adds AI pilots to the co-op room when the mission starts |
| `mission_ai` | Every participating client | Spawns wingmen, runs host-side AI, and lets mission enemies target them |

Both halves are required. Players without `mission_ai` will not see the wingmen. When PvP AI (`pvp_ai` / `match_ai`) is also installed, keep both sets from the same framework release because they share mission lifecycle hooks.

## Use

Put a command in the co-op mission room title; changes apply starting from the next round:

| Title | Effect |
|---|---|
| `!ai` | Fill free player slots with wingmen |
| `!ai hard` | Fill free slots with Hard wingmen (requires [Battle AI](battle-ai.md)) |
| `!ai2` | Add 2 wingmen (capped by free slots) |
| `!ai3 lv4` | Add 3 wingmen from the level-4 pool |
| `!ai3 inf` | Add 3 wingmen with unlimited AI respawns |
| `!ai3 player` | Add 3 wingmen sharing the mission's player life allowance (default) |
| No `!ai` | No wingmen (unless **`仅带 !ai 的房间启用`** is turned off) |

### Key rules in mission play

- **Lives & failure:** By default (`player`), wingmen share the mission's player life allowance. Add `inf` after `!ai` for unlimited AI respawns (native respawn delay still applies, and AI can respawn while humans are waiting). However, **as soon as all humans run out of native lives, the mission fails immediately** even if AI wingmen are still alive; objective, protected-target, and timer rules remain unchanged.
- **Squad size:** Total players never exceed **`任务总席位上限（1–4 名，含真人与 AI）`** (Squad size limit, `1`–`4`, default `4`): wingmen = `SquadSize` minus humans, or fewer if `!aiN` asks for fewer.
- **Pools (`lv1`–`lv5`):** Without `lvN`, rooms use **`默认 AI 等级（1–5，对应下方 1–5 级机体池）`** (Default AI level, `1`–`5`, default `2`). Default pools draw from the game's AI battle bots:
  - `lv1`: Dynames, Nadleeh, Exia, Sword Calamity, Launcher/Sword Strike, Deathscythe Hell, Blitz, Berga-Giros, Palace Athene.
  - `lv2`: Brave, Blu Duel, Aile Strike, Vigna Ghina, Gundam (MC), Hyaku Shiki.
  - `lv3`: Mobile armors (Val-Walo, Big-Zam, Psycho Gundam, Apsalus II).
  - `lv4` / `lv5`: Strike Freedom, Zeta (awakened), Crossbone X3, Sandrock, Infinite Justice, Seravee, Master Gundam, Deathscythe Hell (EW), Heavy Arms (EW), Neue Ziel.
- **Targeting, melee & warps:** Mission enemies normally target humans only; `mission_ai` lets enemies switch to a closer wingman (including melee-only enemy scripts). When a stage warps players to a new area, living wingmen move with them. With [Battle AI](battle-ai.md) enabled, locally controlled wingmen can also use map propulsion pads, re-plan around toggled obstacles, prioritize mission objective targets, clamp vertical aim points against tall bosses/cores, and hold an idle V-formation escort around human teammates between waves.

### Long titles and combined commands

With [extended room titles](room-titles.md) enabled across client, Agent, and Battle servers, `coop_ai` reads commands from the full title (up to 128 characters, at most 512 UTF-8 bytes), e.g., `Weekend mission with friends !ai3 lv4 !rand`. With [per-round random loadouts](room-random.md) enabled, humans randomize each round while wingmen keep their pools. Keep `lv4`, `inf`, or `player` after `!ai` and before `!rand`. Without the title extension, the native 20-byte limit applies. See [combined commands](room-commands.md).

## Settings in Mod Manager

### BattleServer (`任务 AI 队友 · 对战服务端`)

1. Open SDGO Mod Manager, select your BattleServer directory, and go to **`游戏功能`** (Game features).
2. Open **`任务 AI 队友 · 对战服务端`** (Co-op mission wingmen · Battle Server) → **`设置`** (Settings):
   - **`仅带 !ai 的房间启用`** (Require `!ai` in room title): enabled by default. Turn off to add wingmen to every co-op mission automatically.
   - **`默认队友数量（0–3 名，0 = 仅按房名 !aiN 添加）`** (Default wingman count): `0`–`3` (default `0`, which fills all free slots unless `!aiN` specifies a count).
   - **`任务总席位上限（1–4 名，含真人与 AI）`** (Squad size limit): `1`–`4` (default `4`).
   - **`默认 AI 等级（1–5，对应下方 1–5 级机体池）`** (Default AI level): `1`–`5` (default `2`) when no `lvN` is in the title.
   - **`等级 1 机体池（逗号分隔 NPC 编号）`** – **`等级 5 机体池（逗号分隔 NPC 编号）`** (Level 1–5 unit pools): comma-separated NPC IDs.
3. Click **`保存设置`** (Save settings) and **restart the BattleServer**.

> **Owner recipe — Auto-fill wingmen in every mission without `!ai`:**
> Under **`任务 AI 队友 · 对战服务端`**, turn **off** **`仅带 !ai 的房间启用`**, keep **`默认队友数量（0–3 名，0 = 仅按房名 !aiN 添加）`** at `0` and **`任务总席位上限（1–4 名，含真人与 AI）`** at `4`, click **`保存设置`**, and restart the BattleServer. Every co-op mission will now automatically fill empty slots with AI wingmen (e.g., 1 human gets 3 wingmen; 2 humans get 2 wingmen), while hosts can still write `!ai2`, `!ai3 lv4 inf`, etc. in the title when they want a specific count or rule.

### Client (`任务 AI 队友 · 客户端`)

1. Open SDGO Mod Manager, select the game client, and go to **`游戏功能`** (Game features).
2. Open **`任务 AI 队友 · 客户端`** (Co-op mission wingmen · Client) → **`设置`** (Settings):
   - **`敌人可以攻击 AI 队友`** (Enemies can target AI wingmen): enabled by default; lets enemies switch to a wingman closer than their current target.
   - **`敌人索敌距离（游戏距离单位，0–100000，默认 2500）`** (Enemy aggro range): `0`–`100000` (default `2500`); farthest distance at which an enemy switches to a wingman.
3. Click **`保存设置`** (Save settings). Both settings are marked **`即时生效`** (Hot reload) and take effect within **2 seconds**, even mid-mission.

Developer log switches (**`记录房间日志`** on server, **`记录 AI 战斗日志`** on client) appear after clicking **`开发者选项`** (Developer Options).

<a id="adding-more-bot-units"></a>
## Adding more bot units

The easiest way to add your server's playable or custom units to the `lv1`–`lv5` pools (for both co-op wingmen and PvP AI) is **`AI 机体清单`** ([AI mech catalog](ai-catalog.md)), which generates a paired client/server catalog directly in Mod Manager without hand-editing database rows or encrypted `.gdt` files.

If you are authoring standalone NPC bot entries manually instead of using **`AI 机体清单`**, the BattleServer only accepts `tbl_NpcData` entries with `NpcDataID` in **3604001–3607000** paired with matching client table `0198` records; see the manual SQL and binary layout in [Technical details](#technical-details).

## Troubleshooting

Check `sdgo/logs/sdgo.log` in the BattleServer or game directory:

- **No `coop_ai: mission start` line (when `LogRoom=1`):** `coop_ai` is not loaded on that BattleServer, or the room is not a co-op mission.
- **`wingmen not requested`:** The room title has no `!ai` while **`仅带 !ai 的房间启用`** is enabled.
- **`no NPC of LevelN is in the server's AI-NPC list`:** None of the pool's IDs exist in `3604001–3607000` in that server's database.
- **Client log says `matching match_ai lifecycle bridge is required`:** Install paired `mission_ai` and `match_ai` components from the same release and restart the game.
- **Wingmen vanish or never revive:** Update both server and client AI components from the same release, restart updated hosts, and start a new round (`inf` removes only the AI respawn quota).
- **Wingmen appear for host but not a teammate:** That teammate's client is missing `mission_ai`, or its log shows `creating NPC N failed` because its table `0198` lacks NPC record `N`.

## Technical details

### INI keys and developer settings

Values are stored in `[settings]` of each `mod.ini` (no inline comments):

- **`coop_ai`** (`sdgo/mods/coop_ai/mod.ini`, BattleServer restart required): `RequireRoomCommand` (`1`), `DefaultCount` (`0`), `SquadSize` (`4`), `DefaultLevel` (`2`), `Level1`..`Level5`, and developer flag `LogRoom` (`1`).
- **`mission_ai`** (`sdgo/mods/mission_ai/mod.ini`, hot-reloaded within 2 seconds): `EnemiesTargetWingmen` (`1`), `EnemyAggroRange` (`2500`), and developer flag `LogCombat` (`0`, logs each wingman's HP and target every 5 seconds).

### Manual NPC bot registration (`tbl_NpcData` & `.gdt` `0198`)

When building a battle server's AI-NPC list at startup, every row in `GOnlineGame.dbo.tbl_NpcData` with `NpcDataID` in **3604001–3607000** is registered (stock DB has `3604001`–`3604030`). Pool IDs absent from this list are skipped. Adding a manual bot unit requires:

1. **Server database row** in `GOnlineGame.dbo.tbl_NpcData` (stock bots use AI units `3607001`–`3607030`):

   ```sql
   INSERT INTO GOnlineGame.dbo.tbl_NpcData
     (NpcDataID, NpcName, UseUnitID, UseUnitHP, NpcPoint, ObjectHpUp, NpcType, AddUnitEXP,
      AddPoint, BossFlag, NpcUnitLevel, ItemBuffNumber, CreateUnitHp, DestroyUnitHp)
   SELECT 3604031, 'MY NEW BOT', UseUnitID, 16000, NpcPoint, ObjectHpUp, NpcType, AddUnitEXP,
          AddPoint, BossFlag, NpcUnitLevel, ItemBuffNumber, CreateUnitHp, DestroyUnitHp
   FROM GOnlineGame.dbo.tbl_NpcData WHERE NpcDataID = 3604001;
   ```

2. **Client NPC record** in encrypted `GPackData` table `0198` (598-byte rows) plus matching unit entries in tables `0199` and `0245`:

   | Offset | Field |
   |---|---|
   | `0x00` | NPC data ID (`u32`), e.g. `3604031` |
   | `0x05` | Display name (UTF-16) |
   | `0x69` | Unit ID (`u32`), e.g. `3607001` |
   | `0x6D` | AI script name (UTF-16): `VSAI_Gunfighter_01`–`10`, `VSAI_Infighter_01`–`07`, `VSAI_Tanker_01`–`05`, or `VSAI_Stoker_01`–`08` |
   | `0xE5` | HP (`u32`) |

3. **Pool entry:** Add the ID to `Level1`..`Level5` in `sdgo/mods/coop_ai/mod.ini` (and `pvp_ai/mod.ini` if shared) and restart the BattleServer.

<a id="how-it-works"></a>
### Architecture & reverse-engineering notes

Addresses are virtual addresses at preferred base `0x00400000`; symbol names refer to `symbols/<host key>.ini`.

- **Native AI pilot reuse:** In AI battle (room mode 11, `0x004B79D0`) and AI battleship (mode 12, `0x004B88E0`), the server adds full pilot records with bit 31 set, built from `battle.ai_npc_list`. Wingmen reuse this exact representation so hits, kills, and deaths go through normal battle code.
- **Server (`coop_ai`):** Co-op missions are room modes 5, 8, and 10 (exempt from team checks in `0x004B9BF0` and run as `CMissionMode` on clients). After human setup (`0x004B6EB0`), `coop_ai` detours `battle.start_notify` (`0x004B61E0`), reads the lobby room title via `battle.lobby_proc` (`+0x14`, locked at `+0x38`, title length `+0x53` / text `+0x54`), builds each AI pilot (`battle.build_ai_pilot`, `battle.pilot_reset`, `pilot_state_*`, `battle.setup_ai_pilot`) on team 1, and lets `battle.start_notify` broadcast the expanded roster. Infinite respawn (`inf`) only bypasses the native life-quota gate for the targeted wingman; human life scanning still triggers immediate mission failure when all humans reach 0 lives.
- **Client (`mission_ai`):** `CMissionMode::Init` normally spawns only humans even when AI records exist in `room+0x3C` (0x344-byte records). `mission_ai` detours `CMissionMode::Init` (verified by vtable so AI modes 11/12 are untouched) and spawns each AI record using `CAINormalGameMode::Init`'s sequence (`0x004049B3`: `um.find_start_point`, `mode.create_npc` on host or `mode.create_remote_npc` elsewhere, `um.set_player_info`, `um.add_ai_unit`, server ID at `unit+0x2B68`, and `um.calculate_team`).
- **Lifecycle, scripts & warp:** Wingmen retain their registered client object on death and share respawn hooks with `match_ai` via `include/sdgo/mission_ai_lifecycle.h`. `GetPlayer(1..n)` and `GetNumPlayer()` stay human-only. Melee `VSAI_*` scripts calling `SearchLockOnlyPlayer` are redirected for registered wingmen to `SearchLockPlayer` (keeping side, range, and LoS checks). `PlayerWarp` moves locally simulated living wingmen to human destinations and clears stale move/attack requests. `mission_ai.lua` wraps `SearchLockPlayer` each frame (`SDGO_Wingmen()` returns wingman object IDs) and hot-reloads with `mod.ini` within 2 seconds.
- **Unit test:** `mods/mission_ai/test/sim_mission.lua` runs `mission_ai.lua` against a mocked script API (see [framework.md](framework.md#building-testing-packaging)).
