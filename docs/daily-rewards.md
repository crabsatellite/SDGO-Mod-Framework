# Daily double battle rewards

[简体中文](daily-rewards.zh-CN.md) · [Back to the feature index](../README.md) · [Battle contribution rewards](battle-rewards.md)

`daily_rewards` runs on BattleServer. During a daily window in the **server's local time** (by default **18:00 inclusive to 22:00 exclusive**), it doubles normal final battle settlement rewards for **G-points (GB), pilot EXP / rank stars, and unit EXP**.

- **Who configures it:** Server owners only. Players need no client Mod, clock change, or special launcher.
- **How the window is checked:** Evaluated against the server's clock at the moment each player's final settlement is generated, not when the match started or by the player's local clock.

## Setup in SDGO Mod Manager

1. Stop the BattleServer instances you want to configure.
2. Open **SDGO Mod Manager**, select each BattleServer, and open the **`每日双倍奖励 · 对战服务端`** (Daily double rewards · Battle Server) card.
3. Ensure the Mod is enabled and set:
   - **`双倍开始时间（24 小时制 HH:MM，如 18:00）`** (Double start time, 24h `HH:MM`, e.g. `18:00`) — default `18:00`
   - **`双倍结束时间（24 小时制 HH:MM，如 22:00）`** (Double end time, 24h `HH:MM`, e.g. `22:00`) — default `22:00`
4. Save settings and restart all configured BattleServer instances.

Daily transitions follow the server clock automatically—you do not need scheduled restarts. If BattleServers run on different machines, keep their system timezones and clocks synchronized.

### Schedule examples

Times use strict 24-hour `HH:MM` format. Overnight windows are supported.

| **`双倍开始时间（24 小时制 HH:MM，如 18:00）`** | **`双倍结束时间（24 小时制 HH:MM，如 22:00）`** | Effective active period (server local time) | Notes |
| --- | --- | --- | --- |
| `18:00` | `22:00` | 18:00:00 – 21:59:59 | Default evening window (4 hours) |
| `22:00` | `02:00` | 22:00:00 – 23:59:59 and 00:00:00 – 01:59:59 | Cross-midnight window |
| `00:00` | `23:59` | 00:00:00 – 23:58:59 | Nearly all-day window (23 hours 59 minutes) |
| `18:00` | `18:00` | **Rejected** | Equal start and end times are rejected rather than treated as 24 hours; the Mod refuses to load hooks |

## Scope and interaction with other mods

- **Covered paths:** All ten native settlement paths (solo, normal team, Tag, Death Match / Grid, Leader, native AI / battleship, modes 13/14, and missions 5/8/10). Matches that natively grant 0 remain 0.
- **Excluded:** Repair costs, energy use, win/loss/rating, random drops, separate quests/achievements, shop purchases, top-ups, gifts, and GM grants.
- **With [Battle contribution rewards](battle-rewards.md):** Native bonuses are applied first, then `daily_rewards` doubles the final totals once and adds the difference to the event-bonus bucket. When `battle_rewards` is also enabled, it runs later and recomputes GB using its contribution rules and the same `1×` or `2×` window factor (applied once to GB and MB), while pilot/unit EXP remain handled by `daily_rewards`. `battle_rewards` freezes its factor for the match's shared settlement snapshot at boundary transitions. Running `daily_rewards` alone does not add MB payouts or require a wallet worker.

## Verification, disabling, and removal

- **Confirm it is active:** Check `sdgo/logs/sdgo.log` for `loaded Daily double battle rewards` and verify the configured local window. To test outside the normal window without changing the system clock, temporarily set a window covering the current server time, enable **`诊断日志`** (Diagnostic log, visible in developer view) and restart BattleServer; the first 32 active settlements log before/after values (for example `pilot EXP 100->200, G 200->400, unit EXP 300->600`). Restore your normal window and turn off diagnostics afterward.
- **Disable:** Close BattleServer, toggle **`每日双倍奖励 · 对战服务端`** off in Manager, save, and restart BattleServer.
- **Remove only this Mod:** With BattleServer closed, remove `sdgo/mods/daily_rewards/` while keeping the shared framework and other Mods.

## Technical details

- **Supported host:** `BattleServer-548A891D-0046C000` (SHA-256 `f74d16037fc8f4fe49a8041488aabd1948df1b1a9f2d125de9dad4a2347b63a4`). The legacy 2011 MAP does not describe this 2014 binary; Ghidra/REA disassembly and raw x86 decoding locate the settlement dispatcher at `0x0047E4A0` and ten final-settlement branch joins after native bonus aggregation and before unit EXP updates and DB/client packet construction.
- **Hook ABI & rollback:** Uses the framework's `HookSite` API with verified `site` symbols and separate signatures pinning six EBP-relative argument locations (`battle.reward.final.*` and `battle.reward.layout.*`). All ten sites and layouts must verify; registration is queued and any failure rolls back the Mod cleanly without patching the EXE or changing global native event rates. Site detours preserve GPRs, arithmetic/direction flags, x87/SSE state, stack, and Win32 last error.
- **Saturation & config:** Per-settlement fields are 16-bit unsigned values and saturate at `65535` instead of wrapping. Settings are stored in `sdgo/mods/daily_rewards/config.ini` under `[settings]` (`StartTime=18:00`, `EndTime=22:00`, `Trace=0`). When `config.ini` is present it is authoritative; invalid or equal `HH:MM` endpoints reject loading before any hook is installed.
- **Symbol merging on manual updates:** Back up existing framework files, symbol tables, and settings before installing manually. Keep the ten `battle.reward.final.*` and ten `battle.reward.layout.*` entries and merge back any extra custom-Mod symbols after checking conflicts against the actual EXE.
- **CLI & developer tests:**

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File install_server.ps1 -ServerRoot "D:\SDGO\Server" -Role Battle
cmake -S . -B build -A Win32
cmake --build build --config Release --parallel
build/Release/daily_rewards_policy_test.exe
powershell -NoProfile -ExecutionPolicy Bypass -File tests/daily_rewards_runtime_test.ps1
python tools/verify_symbols.py D:/SDGO/Server/BattleServer1/BattleServer.exe
```
