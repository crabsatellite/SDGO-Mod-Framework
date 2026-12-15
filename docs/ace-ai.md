# Ace AI pilots

[简体中文](ace-ai.zh-CN.md) · [Back to the feature index](../README.md)

Ace AI gives eligible bots authored pilot identities (and optional difficulty, HP, and ordinary-attack boosts) in two places:

- **PvP AI players** created in two-team PvP rooms.
- **Friendly mission wingmen** created on the human team.

Enemy mission NPCs and human players are never turned into Aces.

![Ace pilot names in a native PvP battle](ace-ai-demo.webp)

![Ace wingmen and unchanged enemy labels in a native mission](ace-ai-mission-demo.webp)

- **Server owner configures:** Ace spawn chance, effective AI difficulty, HP %, and ordinary-attack % per base tier under **`王牌驾驶员 · 对战服务端`** (Ace AI pilots · Battle Server), plus optional `owner-pilots.json` entries for custom units.
- **Players receive:** the client companion (`ace_ai`) through the server owner's client package or update, with no client-side settings to adjust.

| Component | Installed on | Role |
|---|---|---|
| `ace_ai` | Every participating client | Pilot display catalog (`base-pilots.json`), pilot names, and match-start notices |
| `ace_ai_server` | Every participating BattleServer | Authoritative Ace rolls, effective AI difficulty, HP %, and ordinary-attack % |

Install matching components from the same framework release and restart both the game and BattleServer. `ace_ai` depends on the bundled `match_ai` and `battle_ai` client mods (validated automatically in Manager). Friendly mission wingmen continue working normally when Ace AI is off.

## What players see

- **Pilot names everywhere:** When the server selects an Ace, its overhead nameplate and `TAB` roster entry show the pilot's name instead of the unit name from battle entry onward, preserving native fonts, team colors, and identity across deaths, respawns, and unit/form changes.
- **Fixed battle-chat notices:** At match start, PvP displays at most one fixed notice per actual display team color that has an Ace (`红队出现了王牌驾驶员！` / `蓝队出现了王牌驾驶员！`); co-op missions display `我方出现了王牌驾驶员！` for friendly Aces only. Notices use the game's existing battle chat and do **not** require the AI pilot dialogue service or any API key.
- **Tactical Ace personalities (with [Battle AI](battle-ai.md)):** When `battle_ai` (`0.6.0+`) is active on Medium or Hard, server-rolled Aces (`kAcePilotBit`) also adopt one of six deterministic tactical personalities (`Counter`, `Crossfire`, `Flank`, `Intercept`, `Duelist`, `Sniper`) and rock-paper-scissors attribute target preference rather than acting as pure stat buffs.

## Server-owner settings (`王牌驾驶员 · 对战服务端`)

1. Open SDGO Mod Manager, select your BattleServer directory, and go to **`游戏功能`** (Game features).
2. Open **`王牌驾驶员 · 对战服务端`** (Ace AI pilots · Battle Server) → **`设置`** (Settings). Each base difficulty tier (`Easy`, `Medium（中等）`, `Hard`) has four independent fields:

| Field label in Manager | Default | Notes |
|---|---|---|
| **`Easy：王牌概率（%，0 = 关闭，0–100）`** | `5` | `0`–`100`%; `0` disables Easy Aces |
| **`Easy：王牌实际 AI 难度`** | `Medium` | `Easy`, `Medium`, `Hard`, or `Same` (keep base difficulty) |
| **`Easy：王牌生命倍率（%，100 = 1 倍，1–1000）`** | `100` | `1`–`1000`% (`100` = 1×) |
| **`Easy：王牌普通攻击倍率（%，100 = 1 倍，1–1000）`** | `100` | `1`–`1000`%; scales ordinary weapons only (specials stay native) |
| **`Medium（中等）：王牌概率（%，0 = 关闭，0–100）`** | `5` | `0`–`100`% |
| **`Medium（中等）：王牌实际 AI 难度`** | `Hard` | `Easy`, `Medium`, `Hard`, or `Same` |
| **`Medium（中等）：王牌生命倍率（%，100 = 1 倍，1–1000）`** | `100` | `1`–`1000`% |
| **`Medium（中等）：王牌普通攻击倍率（%，100 = 1 倍，1–1000）`** | `100` | `1`–`1000`% |
| **`Hard：王牌概率（%，0 = 关闭，0–100）`** | `5` | `0`–`100`% |
| **`Hard：王牌实际 AI 难度`** | `Hard` | `Easy`, `Medium`, `Hard`, or `Same` |
| **`Hard：王牌生命倍率（%，100 = 1 倍，1–1000）`** | `120` | `1`–`1000`% |
| **`Hard：王牌普通攻击倍率（%，100 = 1 倍，1–1000）`** | `100` | `1`–`1000`% |

3. Click **`保存设置`** (Save settings) and **restart every modified BattleServer**.

### Example: Manager tuning

Suppose you want Aces to show up regularly in Medium rooms (`15%`), hit slightly harder in Hard rooms (`130%` HP, `110%` ordinary attack), and never appear in Easy rooms (`0%`):

1. Set **`Easy：王牌概率（%，0 = 关闭，0–100）`** to `0`.
2. Set **`Medium（中等）：王牌概率（%，0 = 关闭，0–100）`** to `15`.
3. Set **`Hard：王牌生命倍率（%，100 = 1 倍，1–1000）`** to `130` and **`Hard：王牌普通攻击倍率（%，100 = 1 倍，1–1000）`** to `110`.
4. Click **`保存设置`** (Save settings) and restart the BattleServer.

## Pilot associations & multi-form custom units (`owner-pilots.json`)

The framework ships a public base catalog (`sdgo/mods/ace_ai/base-pilots.json` and `sdgo/mods/ace_ai_server/base-pilots.json`) covering the original unit roster.

If your server adds custom units, supply an optional overlay file with identical bytes at **both**:
- `sdgo/mods/ace_ai/owner-pilots.json` (delivered to players via your client package/update)
- `sdgo/mods/ace_ai_server/owner-pilots.json` (on each BattleServer)

**Important for multi-form units:** include an entry for **every** `unit_id` the unit can use in battle (base form and alternate/transformed forms). Entries matching an existing `unit_id` override the public base catalog; if a custom unit lacks a valid entry, the server skips Ace selection for that unit rather than guessing a name. Do not place `owner-pilots.json` in `sdgo/local-mods/`.

Example `owner-pilots.json` for a fictional two-form custom unit (base unit `90001` and transformed form `90002`):

```json
{
  "schema_version": 1,
  "pilots": [
    {"unit_id": 90001, "display_name": "Authored Ace (Base)", "kind": "named"},
    {"unit_id": 90002, "display_name": "Authored Ace (Base)", "kind": "named"},
    {"unit_id": 90010, "display_name": "Test Squadron Pilot", "kind": "role"}
  ]
}
```

- `unit_id`: unit ID used in battle.
- `display_name`: exact in-game pilot label shown overhead and on `TAB`.
- `kind`: `"named"` for a named character, or `"role"` for an authored role title.

## Troubleshooting

- **No Ace appears:** Confirm the active base difficulty's Ace chance is not `0%`, that the BattleServer restarted after **`保存设置`**, and that the drawn unit has a valid entry in `base-pilots.json` or `owner-pilots.json`.
- **Clients show different names or missing pilot names:** Ensure all clients and BattleServers run matching release versions and identical `owner-pilots.json` bytes.
- **Mission enemies keep their original names:** Expected—Ace AI applies only to PvP AI and friendly co-op wingmen.

## Technical details

- **Configuration keys:** BattleServer settings are stored in `sdgo/mods/ace_ai_server/config.ini` under `[settings]`: `AceChanceEasy|Medium|Hard` (`0..100`, invalid falls back to `5`), `AceDifficultyEasy|Medium|Hard` (`Easy`, `Medium`, `Hard`, `Same`; case-insensitive, `Normal` accepted as an alias for `Medium`, invalid falls back to base tier), `AceHpPercentEasy|Medium|Hard` (`1..1000`, invalid falls back to `100`/`100`/`120`), and `AceAttackPercentEasy|Medium|Hard` (`1..1000`, invalid falls back to `100`).
- **Server-authoritative rolls & fail-closed catalogs:** The BattleServer decides Ace status once per eligible AI at battle start and writes it into the native battle identity; clients never roll independently. Both `owner-pilots.json` paths are declared configuration/content files, so Manager fingerprints their exact bytes (and distinguishes missing overlays). Invalid catalogs fail closed for affected units.
- **Respawn HP reconciliation:** The shared `match_ai` battle-start bridge passes the server's authoritative max HP. On client mode completion after native respawn and skill initialization, `ace_ai` reconciles max HP without healing current HP or multiplying it a second time.
