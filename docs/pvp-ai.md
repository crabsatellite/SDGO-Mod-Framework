# PvP AI players

[简体中文](pvp-ai.zh-CN.md) · [Back to the feature index](../README.md)

Put `!ai` in any two-team PvP room title to add AI opponents and teammates that fight with the game's combat, scoring, respawn, and spectator rules. Normal, death match, Grid, leader, and Tag modes are supported.

![AI teammates and opponents in battle](pvp-ai-demo.webp)

- **Server owner configures:** unit pools, default pool level, and death-match life costs under **`对战 AI · 对战服务端`** (PvP AI · Battle Server) on Battle servers.
- **Players receive:** the client companion (`match_ai`) through the server owner's client package or update, with no per-player setup required.

| Component | Installed on | Role |
|---|---|---|
| `pvp_ai` | Battle servers | Adds AI slots at match start and enforces pool/life-cost settings |
| `match_ai` | Every participating client | Spawns AI units, runs host-side AI, and syncs roster/respawn behavior |

Follow the [installation guide](setup.md#install), then launch the game normally. Battle servers and every participating client (including the host) must use matching components from the same release; restart updated servers and clients before playing.

## Room-title usage

Write the AI command in the PvP room title, ready up, and start normally. AI join when the battle begins.

### Room-title commands

| Title | Effect |
|---|---|
| `!ai coop` | Group humans with the host at start; add no allied AI and fill all remaining slots with opponents |
| `!ai coop fill` | Group humans with the host, then fill both sides; 3 humans in an 8-player room get 1 AI ally vs. 4 AI |
| `!ai coop e4 a0` | Group humans and add exactly 4 opponents; 3 humans get 3v4 with 1 slot left empty |
| `!ai versus fill` | Keep manual or random human teams and fill both sides (same as `!ai fill`) |
| `!ai` or `!ai fill` | Fill both teams within room capacity, normally 4v4 in an 8-player room |
| `!ai3` | Add 3 enemies |
| `!ai e* a0` or `!ai enemy` | Add no allied AI; fill remaining slots with enemy AI |
| `!ai e* a*` | Same as `!ai fill` |
| `!ai e5 a0` | Add exactly 5 enemy AI and no allied AI; 3 allied humans make 3v5 |
| `!ai e2 a1 lv2` | Add 2 enemies and 1 ally from the level-2 unit pool |
| `!ai e3 a2 lv4` | Add 3 enemies and 2 allies from the level-4 unit pool |
| `!ai e3 lv4 hard` | Add 3 level-4 enemies using Hard [Battle AI](battle-ai.md) (`easy`, `medium`, `hard`; default `medium`) |
| `!ai0` or no `!ai` | Do not add AI |

- `eN` and `aN` count **additional AI only**, excluding humans. `*` fills remaining vacancies.
- **Enemy** and **ally** mean opposite or alongside the host's final team at each start, rather than a fixed red or blue color.
- Commands are case-insensitive; `lv1`–`lv5` choose the NPC unit pool.

### Common examples

- **Friends vs. AI:** `!ai coop` (1 human gives 1v7; 3 humans give 3v5; 4 humans give 4v4).
- **3 friends vs. 4 AI:** `!ai coop e4 a0` (or `!ai coop fill` to add 1 AI ally for 4v4).
- **Humans on both sides:** keep native teams; with 1 human per side, `!ai e4 a2` makes 3v5.
- **Fixed 3v3:** create a 6-player room with `!ai`. Bare `!ai` always follows room capacity.

### Human teams and AI fill

Human team placement and AI fill are independent rules:

- **Native teams** (default, or explicit `versus`): keeps manual team picks; in random-team rooms using balanced both-side AI fill (`!ai` / `!ai fill`), uniformly assigns humans and AI together across balanced teams (`C(B, ai1)`-weighted over all balanced human masks, so 3 humans + 5 AI can land as 3-together, host-solo, or host+1 at natural 1/7, 2/7, and 4/7 odds); other non-fill modes preserve native random assignment before placing AI relative to the host's final side. Humans on the opposite side stay opponents.
- **Humans together** (`coop`): groups every human onto the host's selected side at start, then adds AI. This overrides native random teams so friends are never split; the host can choose either side. If a random-team room has not assigned the host a side yet, `coop` uses team 1.

Bare `coop` defaults to opponents only; combine it with `fill`, `enemy`, or exact `eN aN` (such as `!ai coop e4 a1`). Bare `versus` defaults to both-side fill. Pick only one human policy (`coop` or `versus`).

For an 8-player room, the table below lists counts as **host's side / opponent's side**:

| Existing humans | `!ai fill` | `!ai enemy` |
|---|---|---|
| 1 / 0 | Add 3 / 4 AI (4v4) | Add 0 / 7 AI (1v7) |
| 3 / 0 | Add 1 / 4 AI (4v4) | Add 0 / 5 AI (3v5) |
| 2 / 1 | Add 2 / 3 AI (4v4) | Add 0 / 5 AI (2v6) |
| 4 / 0 | Add 0 / 4 AI (4v4) | Add 0 / 4 AI (4v4) |

Each start recalculates current humans, host, and room capacity. Changing sides, joining, leaving, or transferring host updates automatic fill on the next start; mid-match departures do not spawn replacement AI. Exact counts stay strict: `!ai coop e5 a0` gives 3 humans 3v5, whereas a 4th human makes the request exceed capacity and cancels the start (`!ai coop` adapts to 4v4 instead). AI never occupy observer seats or replace humans.

### Capacity and cancelled starts

AI rooms support up to 8 total participants across free slots. Starts are cancelled rather than silently spawning fewer bots when:

- requested AI exceed free slots, host identity is missing, or a unit pool cannot supply them;
- `coop` is used in a full room of 8 humans (no opponent slot remains);
- options are misspelled, repeated, or conflicting (choose one of `fill`, `enemy`, or an `eN`/`aN` count).

### Long titles and random loadouts

With [extended room titles](room-titles.md) enabled on clients, Agents, and Battle servers, `pvp_ai` reads commands anywhere in the full title (up to 128 characters, at most 512 UTF-8 bytes), such as `Friendly practice for newcomers !ai e2 a1 lv4 !rand`. With [per-round random loadouts](room-random.md) enabled, humans draw random owned units each round while AI keep their own pools. Keep AI options like `e2 a1 lv4` after `!ai` and before `!rand`. Without the title extension, the native 20-byte limit applies. See [combined commands](room-commands.md).

### Default `lv1`–`lv5` unit pools

Unless customized or expanded with **`AI 机体清单`** ([AI mech catalog](ai-catalog.md)), the pools draw from the game's built-in AI battle bot roster:

- **`lv1`:** Dynames, Nadleeh, Exia, Sword Calamity, Launcher/Sword Strike, Deathscythe Hell, Blitz, Berga-Giros, Palace Athene.
- **`lv2`:** Brave, Blu Duel, Aile Strike, Vigna Ghina, Gundam (MC), Hyaku Shiki.
- **`lv3`:** Mobile armors (Val-Walo, Big-Zam, Psycho Gundam, Apsalus II).
- **`lv4` / `lv5`:** Strike Freedom, Zeta (awakened), Crossbone X3, Sandrock, Infinite Justice, Seravee, Master Gundam, Deathscythe Hell (EW), Heavy Arms (EW), Neue Ziel.

To add your server's own playable units to `lv1`–`lv5`, use **`AI 机体清单`** ([AI mech catalog](ai-catalog.md)); see [adding more bot units](coop-wingmen.md#adding-more-bot-units) for the unit-pool overview.

### In battle

- **Normal start & TAB roster:** AI activate on the same countdown frame as human players, never early. Hold `TAB` to view AI names, kills, assists, points, and death-match remaining lives.
- **Units, modes & MVP:** Each battle draws non-duplicate units for AI within the mode's point/unit limits, supporting Grid and Tag decks. The AI prefers a lead from the requested `lvN` tier and can draw from lower tiers for the other slots. It targets 10 points across up to four distinct units. With a limited pool and no legal 10-point combination, it uses the highest total it can build for the chosen lead. The Tag Match gauge tracks the deck points still in play. The Mod also supports spectator follow, map hazards, destructible gates, and map propulsion pads (with [Battle AI](battle-ai.md) enabled). AI can earn MVP, but the remaining human host keeps Start permission for the next round.
- **Post-match cleanup:** After settlement, AI leave every client's waiting room cleanly so humans can ready up and start again immediately.

## Manager configuration

### Server owner (`对战 AI · 对战服务端`)

1. Open SDGO Mod Manager, select your BattleServer directory, and go to **`游戏功能`** (Game features).
2. Open **`对战 AI · 对战服务端`** (PvP AI · Battle Server) → **`设置`** (Settings) to adjust:
   - **`默认 AI 等级（1–5，对应下方 1–5 级机体池）`** (Default AI level): pool level (`1`–`5`, default `2`) used when the room title omits `lvN`.
   - **`C 级机体生命消耗（千分比，250 = 约 4 条命，0 = 不扣生命）`** / **`B 级机体生命消耗（千分比，334 = 约 3 条命，0 = 不扣生命）`** / **`A 级机体生命消耗（千分比，455 = 约 2.2 条命，0 = 不扣生命）`** / **`S 级机体生命消耗（千分比，556 = 约 1.8 条命，0 = 不扣生命）`** (Death-match life costs for C/B/A/S AI units in permille): defaults `250` / `334` / `455` / `556` (matching player unit costs; set `0` to keep the stock AI NPC cost).
   - **`等级 1 机体池（逗号分隔 NPC 编号）`** – **`等级 5 机体池（逗号分隔 NPC 编号）`** (Level 1–5 unit pools): comma-separated NPC IDs for each tier.
3. Click **`保存设置`** (Save settings) and **restart the affected BattleServer processes**.

### Client (`对战 AI · 客户端`)

Players receive `match_ai` through the server owner's client package or update and leave it enabled in **`游戏功能`** (Game features). It has no user settings; only developer log switches appear after clicking **`开发者选项`** (Developer Options).

## Troubleshooting

Logs are written to `sdgo/logs/sdgo.log` inside the client or BattleServer folder.

- **No AI spawn:** Check that both `pvp_ai` (BattleServer) and `match_ai` (every client) are enabled and from the same release, confirm the `!ai` command spelling/byte limit, and verify that requested counts fit within free slots (max 8 participants).
- **Start cancelled immediately:** Usually caused by conflicting options (such as mixing `fill` with `eN`), `coop` in an 8-human room, or an empty/unmatched unit pool.
- **Custom pool units missing:** Both server and clients must have matching unit/NPC records; prefer **`AI 机体清单`** ([AI mech catalog](ai-catalog.md)).

## Technical details

- **Configuration storage:** Server settings are stored under `[settings]` in `sdgo/mods/pvp_ai/mod.ini` (no inline comments on value lines):
  - `DefaultLevel` (`1`–`5`, default `2`)
  - `LifeCostGrade1`..`LifeCostGrade4` (defaults `250`, `334`, `455`, `556`; `0` preserves stock cost)
  - `Level1`..`Level5` (comma-separated `tbl_NpcData` IDs in `3604001`–`3607000`)
  - Developer log switches (visible under **`开发者选项`**): `LogRoom` (`1` by default, logs room state at start) and `LogBattle` (`0` by default, logs score/death/respawn events) on `pvp_ai`; `LogErrors` (`0`) and `LogDiagnostics` (`0`) on `match_ai`.
- **Host simulation & synchronization:** The room host's client simulates the AI while remote clients display synchronized copies. Locally simulated AI waiting for transformation confirmation use the native player acknowledgement path so NPC message logic does not re-enter transformation state; completed model-swap animations also finish through the local receiver.
- **Spawn & death-zone handling:** When an AI falls into a DeathZone, the host client sends the standard death report and the server deducts lives and schedules respawn. If native respawn would place an AI on a human's start point, it is returned to its assigned map spawn point with native spawn-collision checks still running (teams larger than a side's spawn count cycle through existing points).
- **Propulsion pads & map objects:** With `battle_ai` enabled, terrain routes can target loaded propulsion pads while native 3D movement retains control of the transit; after arrival, the bot replans from its landing position. Destructible gates and teleports follow native damage, HP preservation, and server removal rules.
- **Wait-room departure:** On settlement, AI exit every client's waiting room through the native room-departure flow without leaving blank rows or `LOADING` placeholders.
- **Role-based Hard battle items (`0.3.8+`):** Classifies registered Hard bots (`Brawler`, `Skirmisher`, `Marksman`) from native compact weapon records (`SlotUnit + 0x70`) alongside emergency `Teleport` (`51002`) on confirmed melee hits and `Hiding` (`51005`) on concentrated fire, allowing `Brawler` units to activate `Hiding` against ranged pokes and combat openings. Inspired by Bilibili creator [孤独的厨二](https://space.bilibili.com/17327084).
- **Shared BattleServer lifecycle observer (`0.3.7+`):** `pvp_ai` exports `SdgoPvpAiRegisterBattleObserverV1` (`include/sdgo/mission_ai_lifecycle.h`) so sibling BattleServer Mods such as `unit_catalog_server` (`order=125`) observe room creation, tick, and teardown without colliding on `pvp_ai` (`order=110`) or `coop_ai` (`order=120`) hooks.
