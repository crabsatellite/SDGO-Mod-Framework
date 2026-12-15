# Battle AI difficulty

[简体中文](battle-ai.zh-CN.md) · [Back to the feature index](../README.md)

Battle AI adds **Easy**, **Medium**, and **Hard** difficulty tiers for [PvP AI](pvp-ai.md) opponents/teammates and [co-op mission wingmen](coop-wingmen.md). It selects tactics, aiming, form changes, movement, and specials dynamically from each bot's current unit, form, and equipped weapons.

- **Room hosts choose:** the difficulty per room right in the `!ai` command, so friends do not need per-PC tweaks.
- **Players & hosts adjust:** client defaults and Medium fire pacing under **`战斗 AI 难度 · 客户端`** (Battle AI difficulty · Client).
- **Server owners configure:** player-style SP, parts, and item rules for AI under **`战斗 AI 资源规则 · 对战服务端`** (Battle AI resource rules · Battle Server) on Battle servers.

| Component | Installed on | Role |
|---|---|---|
| `battle_ai` | Every participating client | Host-side AI decisions, aiming, lead calculation, terrain routing, and form selection |
| `battle_ai_server` | Battle servers | Applies player SP gain/costs, parts, and limited battle items for AI |

Requires matching `pvp_ai` (server) and `match_ai` (client) components from the same framework release. Players receive `battle_ai` through the server owner's client package or update.

## Difficulty comparison

| Feature | Easy | Medium (default) | Hard |
|---|---|---|---|
| **Role** | Original stock AI | Skilled player (unit Lv12) | Expert player (unit EX13) |
| **Attack pacing** | Stock AI script cadence | Continuous C++ policy decisions; **600 ms** minimum between fresh ordinary attack starts by default | Continuous C++ requests whenever native rules allow |
| **Aim & target focus** | Stock AI aim | Turn-reset & strafe-reversal lead prediction, landing-stagger punishes, dynamic reload-range contraction, and low-HP focus | Same lead prediction, stagger punishes, and low-HP focus, plus shared teammate sight, RPS Ace affinities, and co-op objective / tall-boss aim clamping |
| **Movement & defense** | Stock pathing | 3-archetype spacing (`Marksman`/`Skirmisher`/`Brawler`), hysteretic boost control, live projectile sidestep dodge, `480`-radius anti-backstab drift, melee neutral (`Bait`/`WhiffPunish`/`Probe`/`Feint`/`Guard`), and counter-rush peel | Full melee combo & air strafe/flank/orbwalk/shield posture, `1200`-radius repositioning, squad `Rescue`/`Pincer`/`CoverRecovery` coordination (including human teammate peel), and close-range swing cancels |
| **Auto form selection** | Stock behavior | Cooldown-aware form & weapon switching for range/ammo (when **`自动选择战斗形态`** is on) | Same cooldown-aware automatic form selection |
| **Specials (SP)** | Stock rules | Defensive use to escape grabs or clear heavy pressure | Defensive use plus offensive specials on confirmed stunned/melee openings |
| **Parts & battle items** | Stock NPC rules | None added | One legal player part (New-type awakening or martial arts) + one limited item (Teleport or Mirage, 50/45 s native cooldown) |
| **Map awareness** | Stock nodes | Terrain/obstacle routing, anti-loop macro patrol, `DeathZone` avoidance, fall recovery, and map propulsion pads | Same terrain routing and fall recovery, plus legal native 3D aerial climbing, perch siege, diving-sword defense, and idle co-op V-formation escort |

## Room-title usage

The host sets difficulty inside the `!ai` argument span (before any other `!command`). Room-title difficulty overrides the client's local default.

| Room title | Effect |
|---|---|
| `!ai` or `!ai3` | Standard bot count using **Medium** |
| `!ai3 easy` | Stock **Easy** AI |
| `!ai e3 a1 medium` | 3 enemies, 1 ally on **Medium** |
| `!ai3 hard` | 3 enemies on **Hard** |
| `!ai coop e4 lv4 hard` | 4 level-4 **Hard** enemies against grouped humans |

- Keep `easy`, `medium`, or `hard` after `!ai` and before the next `!command`. In `!ai !rand hard`, `hard` sits after `!rand` and does **not** select Hard.
- `lv1`–`lv5` select the NPC unit pool, not the unit's upgrade level or AI difficulty.
- With [extended room titles](room-titles.md) enabled across client, Agent, and Battle servers, full titles up to 128 characters (at most 512 UTF-8 bytes) work, e.g., `Friends practicing together !ai e2 a1 lv4 hard !rand`.

## Settings in Mod Manager

### Client (`战斗 AI 难度 · 客户端`)

1. Open SDGO Mod Manager, select your game client, and go to **`游戏功能`** (Game features).
2. Open **`战斗 AI 难度 · 客户端`** (Battle AI difficulty · Client) → **`设置`** (Settings):
   - **`启用战斗 AI`** (Enable Battle AI): enabled by default; turning it off restores stock AI behavior (**`即时生效`**, hot reload within ~2 seconds after saving).
   - **`自动选择战斗形态`** (Auto-select combat form) — **`即时生效`** (Hot reload, within ~2 seconds): enabled by default for Medium and Hard. Lets bots switch between native forms for range or when ammo runs out (while respecting one-way armor purge and skill-locked forms).
   - **`默认战斗难度`** (Default battle difficulty): `Easy`, **`Medium`** (default), or `Hard` (**`即时生效`**, hot reload within ~2 seconds after saving; overridden whenever the room title specifies a difficulty).
   - **`中等难度：普通攻击最短间隔（毫秒，0 = 连续起手）`** (Medium: minimum interval between ordinary attacks in ms, `0` = continuous) — **`即时生效`** (Hot reload, within ~2 seconds): default **`600`**, range `0`–`2000`. Spaces out fresh ordinary attack starts without interrupting melee combos, beams, specials, or movement. Set `0` for continuous attacks; Hard ignores this setting.
3. Click **`保存设置`** (Save settings).

Additional tuning constants and diagnostic logs appear only after opening **`开发者选项`** (Developer Options).

### BattleServer (`战斗 AI 资源规则 · 对战服务端`)

Open **`战斗 AI 资源规则 · 对战服务端`** (Battle AI resource rules · Battle Server) → **`设置`** (Settings) on each BattleServer and keep **`启用战斗 AI`** (Enable Battle AI) turned on (`重启后生效`, restart required). It lets PvP bots accumulate SP from hits and apply legal player costs, parts, and limited items.

## Practical tuning examples

- **Relaxed PvP practice for newcomers:** Set **`中等难度：普通攻击最短间隔（毫秒，0 = 连续起手）`** to **`1000`** (save with **`保存设置`**—takes effect within 2 seconds, even mid-session) and host rooms with `!ai coop` or `!ai e3 a1 medium`. Bots still aim and move smartly but give newer players breathing room between attacks.
- **High-intensity boss challenge:** Leave client defaults as-is, confirm **`战斗 AI 资源规则 · 对战服务端`** is enabled on the BattleServer, and host with `!ai coop e4 lv4 hard` (4 Hard bots from the level-4 pool with EX13 stats, swing cancels, shield facing, and Teleport/Mirage items).

## Troubleshooting

- **Bots ignore `hard` in the room title:** Confirm the keyword sits right in the `!ai` group (e.g., `!ai3 hard`, not `!ai !rand hard`), that **`启用战斗 AI`** is on in both **`战斗 AI 难度 · 客户端`** (client) and **`战斗 AI 资源规则 · 对战服务端`** (BattleServer), and that all participants use matching framework versions.
- **Bots still act like stock Easy AI:** Check that the room title does not contain `easy`, that you are the room host (only the host's client simulates PvP/wingman AI), and that you clicked **`保存设置`** after enabling **`启用战斗 AI`** (takes effect automatically within ~2 seconds).
- **Diagnosing stuck bots or odd decisions:** Open **`开发者选项`** (Developer Options) in Manager, enable **`记录 AI 决策诊断日志`** (`LogDecisions`), save, restart the client, and inspect `sdgo/logs/sdgo.log`. Keep diagnostic audits off during normal play.

## Technical details

### Client `config.ini` keys (`sdgo/mods/battle_ai/config.ini`)

User-facing defaults live in `config.example.ini` under `[settings]`. All keys below other than the four user-facing settings are developer fields (shown after opening **`开发者选项`**; the 11 historical compatibility items `DecisionMs`, `ReactionMs`, `AttackIntervalMs`, `BurstMs`, `BurstPauseMs`, `TargetHoldMs`, `WeaponHoldMs`, `AimAssist`, `ProjectileLead`, `RangedMinDistance`, and `TacticCooldownMs` are fixed by the program in the current release so edits to them no longer take effect):

| Key | Default | Meaning |
|---|---|---|
| `Enabled` | `1` | Enable enhanced Battle AI (`0` returns control to stock AI; `hot_reload` within ~2 seconds) |
| `AutoTransform` | `1` | Medium/Hard automatic form selection (`hot_reload`) |
| `Difficulty` | `Medium` | Default difficulty (`Easy`, `Medium`, `Hard`) when room title omits it (`hot_reload` within ~2 seconds) |
| `MediumAttackIntervalMs` | `600` | Medium minimum ms between fresh ordinary attack starts (`0`–`2000`, `hot_reload`; ignored by Hard) |
| `DecisionMs` / `ReactionMs` / `AttackIntervalMs` | `0` | Enforced `0` on Medium/Hard (removes artificial think delays) |
| `BurstMs` / `BurstPauseMs` | `0` | Enforced `0` on Medium/Hard (removes artificial burst pauses) |
| `TargetHoldMs` / `WeaponHoldMs` | `0` | Enforced `0` on Medium/Hard (live target/weapon re-evaluation; active native attacks keep ownership) |
| `FarTargetSlack` / `FarTargetRatioPercent` | `900` / `200` | Prevents distant low-HP enemies from pulling bots away from immediate threats (`FarTargetRatioPercent` range `100`–`1000`) |
| `AirStrafe` / `StrafeSwitchMs` / `StrafeDistance` | `1` / `450` / `400` | Air/ranged strafe toggle, direction-switch interval (ms), and distance |
| `JumpMs` / `JumpCooldownMs` / `BoostReservePercent` | `600` / `1500` / `20` | Jump hold duration, jump cooldown, and reserved boost fuel percentage |
| `ThreatMemoryMs` / `TargetMemoryMs` / `PatrolMs` | `1600` / `2500` / `1600` | Threat memory, last-seen target memory, and patrol interval (ms) |
| `AimAssist` / `ProjectileLead` / `MaxLeadMs` | `1` / `1` / `3000` | Native shot-ray correction and physical/learned-speed projectile lead cap (Medium/Hard lock `AimAssist=1` and `ProjectileLead=1`) |
| `RepathMs` / `StuckMs` / `ProgressDistance` / `ArrivalDistance` | `700` / `1400` / `30` / `100` | Navigation replanning, stuck-detection timer, horizontal progress threshold, arrival radius |
| `RecoveryDistance` / `RecoveryMs` / `RecoveryCooldownMs` | `350` / `650` / `1000` | Unstuck lateral/walk recovery distance, duration, and cooldown |
| `SwingCancelChance` / `CoverChance` | `80` / `90` | Hard swing-cancel and cover-peek probability (%) |
| `CoverSearchMs` / `CoverTimeoutMs` | `1600` / `2200` | Hard cover search interval and peek timeout (ms) |
| `OrbwalkStep` / `OrbwalkMs` / `FlankMs` | `120` / `180` / `750` | Hard orbwalk step distance, duration, and flanking window |
| `RangedMinDistance` / `TacticCooldownMs` | `450` / `0` | Legacy ranged spacing and transition throttle (enforced `0` on Medium+) |
| `LogDecisions` | `0` | Developer: rate-limited decision/reason logging (including `Medium ordinary attack pacing observed`) |
| `GeometryBoundsAudit` | `0` | Developer: compares rejected model-shape bounds candidates against native collision; keep `0` in normal play |
| `TerrainRayAudit` | `0` | Developer: compares indexed terrain rays against native traversal; keep `0` in normal play |

### FSM, raycast, collision & target-selection internals

- **Target visibility & life checks:** Enemy life status comes from the native unit lifecycle separately from HP readings (living zero-HP targets remain attackable; knockdown/get-up protection still applies). Line of sight uses pure client collision primitives per target rather than stock shared 2-second caches or mutating shot-test calls. Melee/special perception originates from the unit's native collision sphere; bound guns use the actual native muzzle ray.
- **Navigation, terrain & fall recovery:** PvP maps without navigation nodes route across loaded terrain and static geometry using the unit's collision sphere, bilinear heightmaps, and root normals, checking swept bounds against `DeathZone` volumes. When a destructible floor breaks and a bot begins falling toward a `DeathZone`, it attempts a boost-checked recovery to a nearby supported landing. Routes can also select map propulsion pads (native 3D transit keeps control, then the bot replans on landing).
- **Form selection & native FSM ownership:** `AutoTransform` submits native transform requests at most every 500 ms and holds committed forms for at least 1 second, preserving native animation ownership and reading the committed form's 0-based weapon bank afterward. Medium's `MediumAttackIntervalMs` paces only fresh ordinary attack intents in neutral state without disturbing charges, beams, combos, or specials. Acknowledged zero-damage melee specials complete via the native finalizer across SP-only updates.
- **Easy-mode target search fix:** On Easy or when enhanced control is disabled, `match_ai` fixes the stock `CAINormalGameMode::LockTarget` `1..playerCount` vs `1001+` object-ID and team-1 NPC-branch bug; see [target selection notes (Chinese)](battle-ai-target-selection.zh-CN.md).
- **Scope & safety:** Only locally simulated bots in the reserved AI NPC range are controlled (remote copies, humans, mission enemies, and bosses keep stock control). Object lookups resolve live by ID each observation; memory-readability caches never span across decisions.
- **Native C++ tactical policy engine (`0.5.0+` / `0.6.0`):** Medium and Hard bots run unconditionally on the native C++ engine (`policy_engine.h`, zero Lua fallback), eliminating Lua 5.0's 32-upvalue ceiling and failing loudly at startup if required native symbols are missing. Includes 3-archetype spacing (`Marksman`/`Skirmisher`/`Brawler`), dynamic reload-range contraction, semantic weapon utility, hysteretic fuel management, turn-reset velocity & strafe-reversal lead prediction, landing-stagger punish windows, fighting-game melee neutral (`Bait`/`WhiffPunish`/`Probe`/`Feint`/`Guard`/`HeightChase`), cooldown-aware form selection, plus `0.6.0` Batch 3 upgrades: 128-slot live incoming projectile ray dodging (`native_projectiles.h`), 16-slot squad coordination (`squad_coordinator.h`: `Rescue` peel including human teammates, `Pincer`, `Pursuer`/`Support`, `260u` repulsion, `CoverRecovery`), `Marksman`/`Skirmisher` counter-rush & post-control peel (`counter_rush.h`), legal native aerial climbing & diving-sword defense (`aerial_planner.h`, `0.86` upper-hull sightline), `TeamScoutTable`/`StrideLoopDetector`/`SearchCorridor` macro routing (`macro_routing.h`), `kAcePilotBit`-gated `AcePersona` & RPS matchup weighting (`ace_tactics.h`), and V-formation co-op regroup + tall-NPC vertical `AimPoint` clamping (`mission_tactics.h`). Tactical architecture inspired by Bilibili creator [孤独的厨二](https://space.bilibili.com/17327084) and rewritten cleanly for native multiplayer execution.

### Manual install & developer test commands

Supported executables: client `GOnline-54BE1568-00C97000`, server `BattleServer-548A891D-0046C000`. Manual install (with target processes stopped):

```powershell
./tools/install_battle_ai.ps1 -GameDir D:/Games/SDGO -Source ./build/stage/Release/client
./tools/install_battle_ai.ps1 -GameDir D:/Servers/BattleServer1 -Side Server -Source ./build/stage/Release/server
```

Installer flags: `-FrameworkOnly` updates a framework template without a game executable; `-PvpCombatOnly` limits client updates to `battle_ai` and `match_ai`. Building `battle_ai.dll` and core C++ policy tests (`battle_ai_tactics_offline`, `battle_ai_batch3_offline`, `battle_ai_policy_offline`, etc.) no longer requires Lua 5.0.3; `-DSDGO_LUA50_SOURCE=...` is only needed if you also want the optional legacy Lua test targets:

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A Win32
cmake --build build --config Release --parallel 2
./tests/battle_ai_test.ps1 -GameExe D:/Games/SDGO/GOnline.exe -ServerExe D:/Servers/BattleServer1/BattleServer.exe -AgentExe D:/Servers/AgentServer1/AgentServer.exe
./tests/battle_ai_install_test.ps1 -GameExe D:/Games/SDGO/GOnline.exe -ServerExe D:/Servers/BattleServer1/BattleServer.exe
```

`tools/prepare_battle_ai_sandbox.ps1 -ClientDir D:/Games/SDGO` creates a logged-out test client copy under `build/battle_ai_sandbox/client`.
