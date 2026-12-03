# Battle contribution rewards

[完整中文安装教程](battle-rewards.zh-CN.md) · [Rule tables](battle-reward-design.md) · [MB progression](solo-mb-progression.md) · [Feature index](../README.md)

`battle_rewards` replaces native BattleServer G-point (GB) payouts with contribution-based **GB and MB** rewards calculated from match outcome, kills, effective damage, assists, and (in missions) minion kills and Boss contribution, plus an MB bonus for PvP MVP.

- **Who configures it:** The server owner installs and configures everything in **SDGO Mod Manager** (**`战斗奖励`**). Players use the normal game client and launcher with no client Mod required.
- **Hot reload:** Base multiplier, full policy JSON, human multipliers, gathering bonuses, and daily/weekly MB milestones take effect on new settlements **without restarting BattleServer**.

## Core formula & daily double interaction

```text
final GB / MB = floor(
    1x base & contribution reward * base multiplier * double-time factor
    * human multiplier * active-duration factor
)
```

- **AI matches vs. PvP:** PvP with AI teammates/opponents uses the same payout tier as human-only PvP. AI and spectators never count toward the human multiplier or receive currency.
- **Human multiplier:** Default is `1.1^(effective humans - 1)` (`1×` for 1 human, `1.1×` for 2, `1.21×` for 3, `1.331×` for 4), or you can enable a custom 1–12 human multiplier table.
- **Active duration:** Full scaling is reached at `180` active seconds by default (`45` seconds = `25%`, so low short-round payouts are normal). Matches under `30` active seconds grant `0`, and native short-match / quit eligibility checks still apply. Zero kills still receive the outcome floor if active and eligible.
- **With [Daily double rewards](https://github.com/crabsatellite/SDGO-Mod-Framework/blob/master/docs/daily-rewards.md):** When `daily_rewards` is enabled on BattleServer, `battle_rewards` runs afterward, recomputes GB from its own 1× rules, and applies the `1×` or `2×` daily window factor once to both GB and MB (it never double-multiplies). Pilot and unit EXP remain doubled by `daily_rewards`. See [Rule tables](battle-reward-design.md) for full 1× PvP and mission tables.
- **Optional MB progression:** See [MB progression](solo-mb-progression.md) for configurable daily/weekly MB milestones (off by default; public initial values: **`100 / 400 / 1,000 MB`**).

## Setup and management in Manager

1. Open **SDGO Mod Manager.exe** and select **`服主工具`** (Owner tools) → **`战斗奖励`** (Battle rewards).
2. Expand **`第一步：设置配置文件与游戏／服务器路径`** (Step 1: Set config file & game/server paths; labeled **`工作目录与配置文件路径（点此修改）`** once configured), fill in **`奖励配置工作区目录（首次使用请填一个空文件夹）`** (Rewards workspace directory — empty folder on first use), **`对战服配置文件（BattleServer.ini）`** (BattleServer config file `BattleServer.ini`), **`要安装或更新的对战服务器目录`** (Target BattleServer folder to install/update, stopped), and **`已解压的官方框架包目录（安装／更新时使用）`** (Extracted official framework package folder), then click **`保存位置设置`** (Save location settings).
3. Click **`检查安装 / 更新`** (Check install / update). Resolve any blockers, make sure the target BattleServer is stopped, and click **`按检查结果安装`** (Install per reviewed plan).
4. Click **`启动钱包服务`** (Start wallet service) in the same panel, then start BattleServer normally.
5. Wait until the top banner turns green (confirming BattleServer loaded the matching policy revision and the wallet worker heartbeat is healthy). Use **`保存并发布配置`** (Save & publish config) for the base multiplier or **`保存并发布完整规则`** (Save & publish full policy) to hot-reload live rules without restarting BattleServer.

Keep Manager running while servers are live so the wallet worker delivers queued MB and gathering awards. If Manager restarts or disconnects temporarily, BattleServer still computes contribution payouts and queues durable jobs on disk until the same workspace reconnects. To stop the worker before changing paths or shutting down, click **`停止钱包服务`** (Stop wallet service). See [SDGO Mod Manager](mod-manager.md).

## Tutorial: Weekend Gathering Bonus

Use **`人数倍率与周期聚会奖励`** (Human multipliers & periodic gathering rewards) to give players a fixed currency bonus when playing together with friends (disabled by default; fixed amounts do not multiply by base, event, or human multipliers):

1. Open **`战斗奖励`** in Manager and scroll to **`人数倍率与周期聚会奖励`**.
2. Check **`启用周期聚会奖励`** (Enable periodic gathering rewards).
3. Set **`本人及计数真人的最低有效秒数`** (Minimum active seconds for recipient & counted humans, e.g. `180`), **`周期时区（UTC 分钟偏移，北京时间填 480）`** (Cycle timezone UTC offset in minutes; enter `480` for Beijing time), and keep **`本人及计数真人必须有实际战斗贡献`** checked.
4. Click **`添加聚会规则（初始不发币）`** (Add gathering rule), then configure the new rule:
   - **`规则名称`** (Rule title): `周末四人小队补给` (or `Weekend 4-player squad bonus`)
   - **`启用本条规则`**: Checked
   - **`奖励周期`** (Reset period): **`每周首次`** (`week`, resets Monday `00:00` at the configured offset)
   - **`最低真人数`** (Minimum humans): `4`
   - **`固定 GB`** / **`固定 MB`**: e.g. `10000` GB and `500` MB
   - Scope checkboxes: check **`适用于对战（含AI对战）`** and/or **`适用于任务`**
5. Click **`保存人数与聚会规则`** (Save human & gathering rules).

Each account tracks its own claim across all BattleServers sharing the wallet, so players who already claimed this week's bonus can still play with friends who have not claimed theirs yet.

## Disabling, historical GB compensation, and removal

- **Disable:** Stop the affected BattleServer, toggle `battle_rewards` off in Manager, save, and restart BattleServer.
- **Historical GB compensation:** When complete combat snapshots were unavailable, administrators can compensate verified native credits against comparable healthy settlements using `max(0, target - already_paid)` (normalized by event multiplier and rounded down once). Prepare a private plan per [GB compensation plan](battle-reward-design.md#gb-compensation-plan).

## Technical details

- **Wallet & packet flow:** GB replaces the native base reward row and clears superseded legacy GB bonus rows so animated and skipped result screens match. MB and gathering bonuses enqueue durable jobs (requires native v3 snapshots for gathering; v1/v2 jobs retain original behavior) and execute transactionally via `sp_PocketGC_IO` / `sp_PocketGP_IO` with `(match, account, policy_hash)` / `(account, rule_id, period)` deduplication, then push `0x064B` balance updates through Agent (or refresh on next login/shop query).
- **Mod settings (`sdgo/mods/battle_rewards/config.ini`):** `RuntimeDirectory`, `InstanceId`, `GpPolicy` (`replace` / `native`), `Trace` (`0` / `1`).
- **Maintenance CLI & developer tests:**

```powershell
python tools/recover_battle_reward_gb.py --plan "D:\SDGO-Owner\Recovery\gb-plan.json" --server-ini "D:\SDGO\Server\WorldServer\WorldServer.ini"
python tools/install_battle_rewards.py --battle-dir "D:\SDGO\Server\BattleServer1" --workspace "D:\SDGO-Owner\Rewards" --uninstall --apply  # omit --apply for a dry-run preview
cmake -S . -B build -A Win32
cmake --build build --config Release --parallel
ctest --test-dir build -C Release --output-on-failure
```
