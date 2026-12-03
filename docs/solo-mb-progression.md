# MB progression

[简体中文](solo-mb-progression.zh-CN.md) · [Battle rewards](battle-rewards.md) · [Rule tables](battle-reward-design.md)

Add configurable **daily and weekly fixed MB milestones** (and mission MB floors via the solo progression preset) in **SDGO Mod Manager** → **`战斗奖励`** (Battle rewards).

- **Who configures it:** The server owner enables or presets it in Manager. Players earn milestones automatically through normal play—no extra client Mod or claim button is needed.
- **Default state:** Disabled on new configurations; upgrades preserve existing owner settings and never grant retroactive currency.

## Daily and weekly milestone defaults

| Milestone | Public initial fixed MB |
| --- | ---: |
| First qualifying match each day (`每日首局 MB`) | `100` |
| Three qualifying daily matches, additional (`每日累计额外 MB`) | `400` |
| Twelve qualifying weekly matches, additional (`每周累计额外 MB`) | `1,000` |

- **How matches count:** All three milestones share progress. Solo missions, AI-assisted PvP, and defeats count—no MVP, multiplayer requirement, or consecutive login streak is needed. Each match must pass native settlement eligibility, reach the configured active seconds (default `180`), and deal real combat contribution (damage without a kill qualifies; idle, short, spectator, or AI accounts do not).
- **Reset & multipliers:** Resets daily at `00:00` and weekly on Monday `00:00` (UTC+8 / `Asia/Shanghai`). Progress is shared across all BattleServers using the same wallet account. Fixed milestone MB never multiplies by base, double-time, difficulty, or human multipliers.

## Setup in Manager

1. Open **SDGO Mod Manager** → **`战斗奖励`** and locate **`轻度养成 · 每日与每周 MB`** (Light progression · daily & weekly MB).
2. Either:
   - Click **`预览并应用轻度养成方案…`** (Preview & apply light progression preset…) to keep your existing GB, multipliers, and contribution settings while enabling daily/weekly milestones (`100 / 400 / 1,000 MB`), setting mission 1× clear/fail/cap MB floors to `2 / 0.5 / 5`, and setting PvP 1× win/loss/draw/MVP MB floors to `5 / 3 / 4 / 10`; **or**
   - Customize **`启用日周奖励`** (Enable daily/weekly rewards), **`每局最低有效秒数`** (`180`–`3600`), **`每日首局 MB`**, **`每日累计局数`** (`2`–`20`), **`每日累计额外 MB`**, **`每周累计局数`** (`3`–`100`), and **`每周累计额外 MB`**, then click **`确认保存日周奖励…`** (Confirm & save daily/weekly rewards…).
3. Changes take effect on subsequent settlements without restarting BattleServer (assuming your BattleServer Mod and wallet worker are already updated and connected).

Budget milestones against your own shop prices using: `play days × (daily first + daily milestone) + weekly milestone + gathering bonus`, plus ordinary match payouts.

## Technical details

- **Installation & protocol requirement:** Update both Battle Mod and Manager via **`检查安装 / 更新`** → **`按检查结果安装`** so the three owned progression SQL tables/procedures (`owner/rewards/sql/battle_reward_progression.sql`) are installed alongside native wallet procedures. Daily/weekly milestones require native v2+ jobs; older pending v1 jobs still pay ordinary MB without inventing milestone progress.
- **Snapshot & atomicity:** BattleServer freezes the policy revision and original match-end timestamp (`completed_unix`). Progress updates, fixed milestone MB, `sp_PocketGC_IO` credits, and milestone receipts commit in one transaction separately from ordinary battle MB, so retries never double-count or double-pay. Keep `runtime/policies`, queued jobs, and database receipts intact; players refresh balances via `0x064B` notifications, login, or shop queries.
