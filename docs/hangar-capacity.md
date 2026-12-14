# Automatic native hangar capacity

[简体中文](hangar-capacity.zh-CN.md) · [Back to the feature index](../README.md)

`hangar_capacity` is a WorldServer Mod that automatically ensures at least `MinTotalSlots` (`1200` default) and dynamically maintains `HeadroomSlots` (`240` default) free slots above owned units up to `MaxTotalSlots` (`3600` default, configurable up to `6000`) on login and capacity queries, including native page fetches (`>= 200`) and slot moves above `1200`.

| Item | Details |
|---|---|
| Who configures it | Server owners |
| Where | WorldServer (`hangar_capacity`) |
| Effect | Dynamically maintains hangar capacity (`1200–6000` slots) with headroom, per-account locking, and `>1200` native paging/slot-move support |

## Setup

1. Install a server build containing `hangar_capacity` into a stopped WorldServer directory (for example, `powershell -ExecutionPolicy Bypass -File install_server.ps1 -ServerRoot "D:\Server\WorldServer" -Role World`).
2. Confirm that the server's `<exe-name>.ini` contains `[DB Game] DBName` and that its SQL login has read, capacity-update and slot-pool insert permissions.
3. Open **SDGO Mod Manager**, select that WorldServer under **`当前目录`** (Current Directory), and go to **`游戏功能`** (Game features).
4. Switch on **`自动机库容量 · World 服务端`** (Automatic hangar capacity · World Server) — it defaults to **off**.
5. Restart WorldServer.

## How it behaves

- **Applies on login & capacity queries:** Capacity is checked before inventory capacity allocation (`sp_GetCountUserUnits`), using per-account locks (`sdgo.hangar_capacity.account.v2.<account>`) so unrelated players never serialize each other, and extending the `tbl_UserUnitSlotNumberList` pool lazily (`1..6000`) only when missing slots exist.
- **Non-destructive:** Accounts that already exceed the computed target keep their larger capacity. The Mod never creates or removes units and never shrinks capacity if disabled later.
- **Supports `1200–6000` native pages & moves:** Hooks `COleGameDB::sp_GetUserUnitPage_V2` (for `pageIdx >= 200`) and `COleGameDB::sp_ChgUserUnit_Slot_V3` (when destination slots exceed `1200`) over WorldServer's leased OLE DB connection without altering original `dbo.sp_*` procedures on disk.

## Technical details

- **Configurable policy & owner settings (`mod.ini`, visible in Manager):**
  - **`最低机库容量（格，1200–6000）`** (`MinTotalSlots`, default `1200`)
  - **`自动预留空位余量（格，0–1200）`** (`HeadroomSlots`, default `240`)
  - **`自动扩张上限（格，1200–6000）`** (`MaxTotalSlots`, default `3600`, max `6000`)
  - **`容量事务锁等待上限（毫秒，0 = 不等待）`** (`LockTimeoutMs`, default `1000`, `0–5000` ms)
  - **`容量命令超时上限（秒，1–10）`** (`QueryTimeoutSeconds`, default `3`, `1–10` s; must satisfy `LockTimeoutMs < QueryTimeoutSeconds * 1000`)
- **SQL contract & isolated native verification:** Build `hangar_capacity_sql_emit`, `hangar_capacity_sql_test`, `hangar_capacity`, and `sdgo_core`, and run `ctest --test-dir build -C Release -R "^hangar_capacity_.*offline$"` for offline SQL emission and ABI checks. Full database integration tests run against an isolated native SQL Server instance (see [native testing](game-test.md)); never test against production data or Docker containers. See the [native contract](investigations/hangar-capacity-native.md) for the 1200-slot boundary, packet/adapter ABI, and symbol checks.
