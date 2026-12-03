# New-account starter profile

[简体中文](new-account-profile.zh-CN.md) · [Back to the feature index](../README.md)

A server-side fix for `WorldServer`, enabled by default. The stock server gives every newly registered account `9,999,999` GP and cash and writes rank `15/1` on first pilot creation. With this Mod enabled, new players start with **5,000 GP, 0 cash, and Corporal (`5/1`)**, and any automatic unit grant at first profile creation keeps at most **one** unit. Player clients do not need any Mod for this.

## Configure in Mod Manager

1. Open SDGO Mod Manager, select your `WorldServer` directory in the top **`当前目录`** (Current Directory) dropdown on **`游戏功能`** (Game features), and make sure **`新账号默认配置`** (New-account starter profile) is switched on.
2. Click **`设置`** (Settings) on the **`新账号默认配置`** card to adjust the starter values:

| Manager label | Default | Range in UI | Meaning |
| --- | --- | --- | --- |
| **`初始 GB`** (Starting GB) | `5000` | `0..2147483647` | Starting GP |
| **`初始 MB`** (Starting MB) | `0` | `0..2147483647` | Starting cash |
| **`初始军衔`** (Starting rank) | `5` | `1..15` | Starting rank (`tbl_Levelname` row must exist) |
| **`初始军衔子等级`** (Starting rank step) | `1` | `1..5` | Starting rank step |
| **`初始机体数量上限`** (Initial unit cap) | `1` | `0..64` | Maximum automatic units kept on first profile creation |

3. Click **`保存设置`** (Save settings) in the bottom save bar, then **restart `WorldServer`** so the updated `config.ini` takes effect.

### Example: starter server setup

Suppose you want new players to start as Private (`1/1`) with `10,000` GP, `0` cash, and **no** auto-granted starter units (so they only pick their starter normally):

1. Set **`初始 GB`** to `10000`, **`初始 MB`** to `0`, **`初始军衔`** to `1`, **`初始军衔子等级`** to `1`, and **`初始机体数量上限`** to `0`.
2. Click **`保存设置`** and restart `WorldServer`.
3. Create a new test account and verify its starting currency, rank, and hangar.

Note that **`初始机体数量上限`** (`InitialUnitLimit`) is **not** a hangar capacity limit—it only caps units inserted automatically during first pilot creation (for example, if your server runs `sp_InsertUserUnitAll*` and auto-grants 100 units, `1` keeps one and `0` keeps none). Later shop purchases, capsules, and rewards are unaffected.

## What it changes (and what stays untouched)

- **New accounts & first profiles**: Newly registered accounts receive the configured wallet, and first-time pilot creations receive the configured rank, matching `tbl_Levelname` experience, and wallet (including older accounts that never created a pilot before).
- **Existing pilots**: Existing pilots are never reset—their currency, experience, rank, units, and rewards stay intact.
- **Native starters & safety**: Native starter items, skills, and operators are preserved. If creation fails or the database session is unavailable, the transaction rolls back cleanly rather than falling back to stock `9,999,999` defaults.
- **Turning off**: Toggle **`新账号默认配置`** off in Manager and restart `WorldServer` to restore stock rules for future accounts while keeping existing pilots intact.

## Technical details

### Standalone server install & logs

Install on every `WorldServer` instance that creates new players (Battle, Agent, and Store servers do not need it). Stop `WorldServer`, run from the extracted server package, and restart:

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File install_server.ps1 -ServerRoot D:\Server\WorldServer -Role World
```

Verify `sdgo/logs/sdgo.log` prints `new-account defaults active: ...`. Settings are written to `sdgo/mods/new_account_profile/config.ini` (`InitialGP`, `InitialCash`, `RankNumber`, `RankStep`, `InitialUnitLimit`; manual `config.ini` edits allow `RankNumber` `0..20`). Note that `install_server.ps1 -Uninstall` removes the entire server framework, not just this Mod.

### Hooks, OLE DB transaction, and database layout

- **Supported host**: `WorldServer-548A86E3-0010C000`.
- **Hook symbols**: `starter.login`, `starter.login_layout`, `starter.profile`, `starter.profile_layout`, and `starter.connection_command`.
- **Transaction mechanics**: The Mod reads only `[DB StoreBilling] DBName` from `WorldServer.ini` (never passwords; Common, Game, and Billing databases must share the SQL instance as in stock). It wraps the verified registration and first-profile calls in a transaction on the server's borrowed OLE DB session, applies the configured values (including capping rows from `sp_InsertUserUnitAll*` by earliest hangar slot and unit ID while updating counters and selected-unit references in the same transaction), and publishes the result only after commit. Concurrent initializations are rechecked under locks.

<a id="developer-tests"></a>

### Developer tests

Run the unit policy tests with `ctest -R new_account_policy_test`. End-to-end SQL integration tests run against an isolated local native SQL Server test instance (never production data) using `tests/run_new_account_sql_test.py` with local test credentials and `--out build/starter-sql-check`.
