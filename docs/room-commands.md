# Combined room-title commands

[简体中文](room-commands.zh-CN.md) · [Back to the feature index](../README.md)

Several gameplay Mods share a single room-title command grammar so you can combine AI bots, difficulty, unit pools, random loadouts, and enhancement systems in the same room. Separate commands with spaces; all commands and keywords are case-insensitive.

## Complete command cheat sheet

| Feature | Command / option | Meaning |
|---|---|---|
| **[PvP AI](pvp-ai.md)** | `!ai` or `!ai fill` | Fill both teams up to room capacity (max 8 participants) |
| | `!aiN` (e.g. `!ai3`) | Add `N` enemy AI (`!ai0` adds none) |
| | `coop` / `versus` | `coop`: group all humans with host (default: enemy-only fill); `versus`: keep manual/random human teams (default: both-side fill) |
| | `fill` / `enemy` / `eN` / `aN` / `e*` / `a*` | Control exact counts (`eN` enemies, `aN` allies) or fill vacancies (`*`); `enemy` equals `e* a0` |
| | `lv1`–`lv5` | Choose NPC unit pool (`1`–`5`) |
| **[Mission wingmen](coop-wingmen.md)** | `!ai` / `!aiN` | Fill free co-op mission slots (or add `N` wingmen) |
| | `lv1`–`lv5` | Choose NPC unit pool (`1`–`5`) |
| | `player` / `inf` | `player` (default): share mission player life allowance; `inf`: unlimited AI respawns (mission still fails if all humans lose all lives) |
| **[Battle AI](battle-ai.md)** | `easy` / `medium` / `hard` | Set AI difficulty inside the `!ai` span (default `medium`: Lv12; `hard`: EX13; `easy`: stock AI) |
| **[Per-round random loadouts](room-random.md)** | `!rand` or `!random` | Draw each human's unit or 10-point deck from their own hangar every round |
| **[Enhancement system](over-custom.md#room-systems)** | `!oc` / `!g1` / `!g2` | When server is in `room` mode: use OC (`!oc`), G改 1.0 (`!g1`), or G改 2.0 (`!g2`, default); if both `!oc` and `!g1` appear, `!oc` wins |

## Short titles (native 20-byte limit)

Without extended room titles enabled, room names hold at most **20 bytes**. Keep combinations compact:

| Title | Effect |
|---|---|
| `!rand !ai` | Randomize humans each round; default AI fill for the mode |
| `!rand !ai3` | Randomize humans; 3 enemies in PvP or 3 wingmen in missions |
| `!ai3 inf !rand` | Mission: 3 infinite-respawn wingmen + random human units |
| `!ai3 player` | Mission: 3 wingmen sharing player lives |
| `!ai e2 a1 lv4 !rand` | PvP: 2 enemies, 1 ally from level-4 pool + random humans (`19` bytes) |
| `!rand !ai e2 a1 lv4` | Same as above (order of `!commands` can be swapped) |
| `!ai coop !rand` | PvP: group humans with host, fill opponents only + random humans |
| `!ai coop fill` | PvP: group humans with host and fill both sides (3 humans in 8-slot room → 4v4) |
| `!ai coop e4 a0` | PvP: group humans and add 4 opponents only (3 humans → 3v4) |
| `!ai enemy !rand` | PvP: keep human teams, fill remaining slots with enemy AI + random humans |
| `!ai e5 a0 !rand` | PvP: exactly 5 enemies, 0 AI allies + random humans |
| `!ai e2 a1 !g1` | PvP (`room` mode): 2 enemies, 1 ally using G改 1.0 parts |
| `!ai coop !oc` | PvP (`room` mode): humans vs. AI using OC enhancement |

## Extended titles (up to 128 characters)

With [extended room titles](room-titles.md) enabled in SDGO Mod Manager across **`长房名 · 客户端`** (`room_titles` on every client), **`长房名 · Agent`** (`room_titles_agent` on Agents), and **`长房名 · 对战服务端`** (`room_titles_server` on Battle servers)—plus updated `coop_ai`, `pvp_ai`, `room_random`, and Battle AI components—commands anywhere in the title are read up to **128 characters (at most 512 UTF-8 bytes)**:

| Mode | Full title example | Result |
|---|---|---|
| Mission | `Weekend mission with friends !ai3 lv4 !rand` | 3 level-4 wingmen + random human units |
| PvP | `Friendly practice for newcomers !ai e2 a1 lv4 !rand` | 2 enemies, 1 ally (level-4 pool) + random human units |
| PvP (Hard + OC) | `Friends practicing together !ai e2 a1 lv4 hard !rand !oc` | Same bots on Hard Battle AI + random humans + OC system |

All underlying gameplay Mods (`pvp_ai`, `coop_ai`, `room_random`, `oc_custom_*`) must still be installed and enabled independently; extended titles only transport the full room name and wait for server confirmation before allowing Start.

## Syntax rules and common pitfalls

- **Keep `!ai` options before the next `!command`:** Options such as `e2`, `a1`, `lv4`, `coop`, `inf`, or `hard` belong to `!ai` only if they appear **after `!ai` and before the next `!command`** (even an unknown `!command`).
  - Correct: **`!ai lv4 !rand`** or **`!ai e2 a1 hard !rand`**
  - Wrong: **`!ai !rand lv4`** (`lv4` falls under `!rand`, so AI stay on the default level!) or **`!ai !rand hard`** (`hard` does **not** select Hard AI!).
- **Spaces are required around commands:** Tokens glued to words (`!aim`, `room!ai3`, `!ai3x`, `!rand!ai3`) are ignored.
- **First valid command wins:** If a `!command` is repeated, the first valid occurrence is used.
- **Do not mix conflicting AI policies:** Pick one human team rule (`coop` or `versus`) and one AI population rule (`fill`, `enemy`, or numeric `eN`/`aN`).

## Technical details

- **Shared parser C ABI:** Core exposes `FindRoomCommand` in `include/sdgo/sdgo_api.h` and the header helper `sdgo::room_commands::Find` in `include/sdgo/room_commands.h` (with an identical fallback when running on an older core). `SdgoRoomCommand` returns the command and argument byte spans without modifying the title buffer; optional trailing digits (e.g. `!ai3`) are enabled via `SDGO_ROOM_COMMAND_ALLOW_COUNT`. The `HookSite` layout used by earlier mods stays intact, and `FindRoomCommand` is bounded, stateless, and thread-safe.
- **Full-title provider:** `include/sdgo/room_titles.h` provides the confirmed full title to consuming server Mods; without the three `room_titles*` Mods enabled, consumers read the native 20-byte title.
- **Per-mod isolation & `ai_catalog`:** Each server Mod hooks its own site (preserving core's single-owner-per-hook rule). When optional `ai_catalog` is installed on the host, updated `pvp_ai`/`coop_ai` read its in-process pool provider without altering their `mod.ini` files.
