# Battle rewards: rules and native settlement

[中文完整规则](battle-reward-design.zh-CN.md) · [Deployment & tutorial](battle-rewards.md) · [MB progression](solo-mb-progression.md)

Complete 1× payout tables, scaling formulas, and compensation rules for `battle_rewards` (GB maps to native `f_GP`, MB maps to native `f_GC`).

## Core formula

```text
final GB / MB = floor(
    1x reward * base multiplier * event multiplier * human multiplier * active duration factor
)

PvP 1x reward     = outcome floor + capped personal contribution + PvP MVP bonus
Mission 1x reward = min((clear/fail floor + capped mission contribution) * difficulty, mission 1x cap)
```

- **Effective humans:** Counted across all unique, qualifying human players in the room (not just one team). AI and spectators never count. If a custom 1–12 human table is enabled in **`战斗奖励`**, it overrides the default `1.1^(effective humans - 1)` curve.
- **Active duration:** Full scaling at `180` active seconds; minimum `30` active seconds to qualify (native short-match / disconnect eligibility checks still take precedence). Zero kills still earn the outcome floor if active and eligible.
- **Fixed bonuses:** Daily/weekly milestones and gathering bonuses never multiply by base, event, or human multipliers.

| Effective humans | Default human multiplier | Total factor at base `10×` + double time (`2×`) |
| --- | ---: | ---: |
| 1 | `1` | `20` |
| 2 | `1.1` | `22` |
| 3 | `1.21` | `24.2` |
| 4 | `1.331` | `26.62` |
| 8 | `1.9487171` | `38.974342` |
| 12 | `2.85311670611` | `57.0623341222` |

## Default 1× payout tables

All values below are configurable starting defaults in `owner/rewards/policy.example.json`.

### PvP (including AI-assisted PvP)

| Item | GB (1×) | MB (1×) |
| --- | ---: | ---: |
| Win floor | `500` | `2` |
| Loss floor | `300` | `1` |
| Draw floor | `400` | `1.5` |
| Per effective kill | `60` | `0.2` |
| Per assist (≥10% HP damage in one life) | `20` | `0.1` |
| Per 1,000 effective damage | `15` | `0.1` |
| Personal contribution cap | `400` | `2` |
| PvP MVP bonus (outside contribution cap) | `200` | `6` |

### Missions (PvE)

| Item | GB (1×) | MB (1×) |
| --- | ---: | ---: |
| Clear floor | `100` | `0` |
| Fail floor | `35` | `0` |
| Per minion kill | `2` | `0` |
| Per Boss personal credit (proportional HP damage) | `45` | `0.5` |
| Per 1,000 effective damage | `1` | `0` |
| Mission contribution cap | `150` | `1.5` |
| Post-difficulty 1× total cap | `300` | `2` |

- **Difficulty multipliers:** Normal `×1`, Hard `×1.25`, Expert `×1.5`. Missions do not pay PvP MVP.
- **Boss credit:** Split proportionally by actual HP damage rather than last hit only (two Bosses contributed halfway each sum to `1`). Total team credit per Boss cannot exceed `1`, and personal credit cannot exceed Bosses defeated.

## Same-condition examples (3 min, 4 humans, 10× base, 2× event)

Exact rational arithmetic rounds down once at the very end (`26.62×` total multiplier):

| Scenario | 1× GB / MB | Final GB / MB |
| --- | ---: | ---: |
| Normal mission: 15 minions, 1 Boss credit, 8,000 damage | `183 / 0.5` | `4,871 / 13` |
| PvP loss: 2 kills, 6,000 damage | `510 / 2` | `13,576 / 53` |
| PvP win: 3 kills, 8,000 damage | `800 / 3.4` | `21,296 / 90` |
| Same PvP win with MVP | `1,000 / 9.4` | `26,620 / 250` |

## Technical details

### Settlement integration contract

- **Collector & snapshots:** The native BattleServer collector supplies outcomes, combat stats, MVP, and unique human accounts. All players share one frozen policy/event snapshot per match (`model.preview_match` enforces unique accounts and Boss-credit invariants for offline previews only; browser previews never authorize payouts).
- **Double-time & legacy boundary:** `daily_rewards` provides a `1` or `2` event factor consumed once. New 1× policy values replace—never multiply on top of—existing boosted `tbl_TeamExp` / `tbl_GridExp` / `Server_Event_ExpMultiplier.sql` tables.
- **Native hooks & caps:** Mission modes 5/8/10 read NPC identity from `BattlePilot+0x1CEC -> NpcData[0]` matched against `(MissionID, NpcDataID)` (never `BattleUnit+0`). `objective` coefficients stay `0` because the current native adapter does not supply that statistic. Because native GB fields are 16-bit (`65,535` max), the safe base-multiplier cap for the default policy at 12 humans + 2× event (`62,768` GB) is `10.440894`; over-cap policies fail validation rather than truncating.

### GB compensation plan

`tools/recover_battle_reward_gb.py` consumes a private JSON plan:

| Field | Meaning |
| --- | --- |
| `schema_version`, `method` | `1` and `healthy_average_gb` |
| `expected_scope` | Lowercase `ScopeId` from `SdgoBattleRewardWalletMeta` |
| `expected_data_root` | Absolute directory containing all files of the StoreBilling database |
| `samples` | Healthy records (`source`, `event_multiplier`, `match_id`, `plan_hash`) matching `SdgoBattleRewardMbReceipt` |
| `sources` | Affected records (`source`, `event_multiplier`) |
| `entries` | Output of `owner.rewards.gb_recovery.build_entries(samples, sources)` |

Each `source` contains `account`, `gb`, `after`, `local_time`, and `table` (battle credits `f_from=2`, `f_etc=1` only). Execution writes `SdgoBattleRewardGbRecovery` receipts and credits the difference via `sp_PocketGP_IO` with reason `31603`.

### Verification commands

```powershell
python -m unittest discover -s tests -p "test_battle_reward_model.py" -v
python -B -m unittest discover -s tests -p "test_battle_reward_http.py" -v
python -B -m unittest discover -s tests -p test_reward_gb_recovery.py -v
```
