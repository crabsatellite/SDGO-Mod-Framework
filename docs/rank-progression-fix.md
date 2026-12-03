# Battle rank progression fix

[简体中文](rank-progression-fix.zh-CN.md) · [Back to the feature index](../README.md)

Prevents battle settlement on WorldServer from lowering a pilot's rank when earning experience. Players need no client update.

| mod | host | part |
|---|---|---|
| `rank_progression_fix` | WorldServer | the whole feature |

## What it fixes

The native SQL procedures `dbo.sp_SetBattleExp_V4` and `dbo.sp_SetGridBattleExp_V2` use a faulty comparison when deciding whether to update a pilot's rank. Whenever the EXP-derived rank has a higher sublevel, it overwrites a higher major rank—for example, a pilot at rank **15-1** with 30,090 EXP gains 20 EXP and drops to **5-2**.

With this fix active, battle settlement only promotes or advances rank upward while leaving EXP, rewards, battle counts, normal promotions, native 15-5 and ranked-tier limits, and leaderboard recalculation unchanged. Ranks lost before installing the fix are not restored automatically.

## Installation and status

Stop the target WorldServer, install the server package with the `World` role, and start WorldServer normally:

```powershell
powershell -ExecutionPolicy Bypass -File .\install_server.ps1 -ServerRoot "D:\Server\WorldServer" -Role World
```

Every WorldServer that settles battles must load it (sharing one database is not enough). In SDGO Mod Manager it appears under **`内置修复`** (Built-in Fixes) as **`军衔回退修复`** with **`自动生效`** (Automatic) and no user settings.

The mod reads only the database name from WorldServer's `[DB Game]` section and reuses the server's existing database session without reading credentials. That database account must be allowed to read the two native procedures and create the mod's own schema, state table, and procedures.

For troubleshooting, open **`开发者选项`** (Developer Options), toggle the fix off in **`内置修复`** (Built-in Fixes), and restart WorldServer; unused SQL objects created by the mod can safely stay in the database.

## Logs and troubleshooting

| log line | meaning |
|---|---|
| `rank progression routing installed ...` | loaded; waiting for the first battle settlement |
| `rank policy active for normal battle` / `Grid/Tag` | settlements of that kind now route through the corrected copy |
| `rank policy unavailable; native command retained: ...` | the corrected copy could not be prepared; that call used the original procedure |
| `host INI needs [DB Game] DBName ...` | `[DB Game] DBName` is missing in WorldServer INI; the mod stays inactive |

## Technical details

On `WorldServer-548A86E3-0010C000`, the mod hooks `rank.execute`, `rank.execute_rows`, `rank.connection_layout`, `rank.command.battle`, and `rank.command.grid`. On the first matching settlement, it creates corrected copies inside its own `sdgo_rank_progression_fix` schema (leaving original `dbo` procedures untouched), changing only the rank comparison:

```sql
IF(@UserLevelNumber < @newlevel OR
   (@UserLevelNumber = @newlevel AND @UserLevelStep < @NewLevelStep))
```

Only those two exact command strings are redirected, and the descriptor's command pointer is restored after each call. Preparation runs in one transaction under an application lock, checks ownership, supported comparison, definition hashes, and SQL options, and refuses unknown definitions, foreign `sdgo_rank_progression_fix` schemas, or externally edited copies without touching any existing transaction on the borrowed session.

Developer tests: `ctest` runs offline C++ tests; `tests\rank_progression_db_test.ps1 -ServerIni "D:\Server\WorldServer\WorldServer.ini" -OriginalBackup "D:\Maintenance\original-rank-procedures.json" -BuildDir build` creates an isolated scratch database with synthetic pilots.
