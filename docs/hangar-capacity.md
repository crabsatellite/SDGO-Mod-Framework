# Automatic native hangar capacity

[简体中文](hangar-capacity.zh-CN.md) · [Back to the feature index](../README.md)

`hangar_capacity` is a WorldServer Mod that automatically ensures **at least 1200 hangar slots** for both new and existing accounts on login. Players use their ordinary client with no client Mod, extra ports or special launcher required.

| Item | Details |
|---|---|
| Who configures it | Server owners |
| Where | WorldServer (`hangar_capacity`) |
| Effect | Guarantees at least `1200` hangar slots on each account's next login |

## Setup

1. Install a server build containing `hangar_capacity` into a stopped WorldServer directory (for example, `powershell -ExecutionPolicy Bypass -File install_server.ps1 -ServerRoot "D:\Server\WorldServer" -Role World`).
2. Confirm that the server's `<exe-name>.ini` contains `[DB Game] DBName` and that its SQL login has read, capacity-update and slot-pool insert permissions.
3. Open **SDGO Mod Manager**, select that WorldServer under **`当前目录`** (Current Directory), and go to **`游戏功能`** (Game features).
4. Switch on **`自动机库容量 · World 服务端`** (Automatic hangar capacity · World Server) — it defaults to **off**.
5. Restart WorldServer.

## How it behaves

- **Applies on next login:** Capacity is checked and raised right before an account's initial inventory allocation. Already logged-in players see `1200` slots on their next normal login; live sessions are not resized mid-login.
- **Non-destructive:** Accounts that already have `1200` or more slots keep their larger capacity. The Mod never creates units, never alters wallets or active sortie selections, and never shrinks capacity if you disable or uninstall it later.
- **No custom capacities above 1200:** Online growth and capacities beyond `1200` are not supported by this Mod.

## Technical details

- **Database policy & native formula:** On each account's first inventory-capacity query, `hangar_capacity` borrows the authenticated native SQL session (without copying or logging credentials) inside a bounded transaction: it validates the database name, schema and native capacity getter signature, fills missing slot numbers `1..1200` in `tbl_UserUnitSlotNumberList`, and raises `ExpandSlotCount` to `1176` if lower (native total capacity is `24 + ExpandSlotCount`).
- **Safety checks & rollback:** Any active/implicit transaction, enabled DML trigger on the two capacity tables, identity/computed capacity column, or schema mismatch causes an immediate rollback and returns the native database-failure reply so the account can safely retry without partial state. Error logs omit account identities, SQL text and credentials. The hook site is independent of rank and starter-profile hooks, and works alongside `hangar_manager`.
- **Developer settings (`mod.ini`, visible under `开发者选项`):**
  - **`容量事务锁等待上限（毫秒，0 = 不等待）`** (`LockTimeoutMs`, default `1000`, `0–5000` ms)
  - **`容量命令超时上限（秒，1–10）`** (`QueryTimeoutSeconds`, default `3`, `1–10` s; must satisfy `LockTimeoutMs < QueryTimeoutSeconds * 1000`)
- **SQL test suite & contract:** Build `hangar_capacity_sql_emit`, `hangar_capacity_sql_test`, `hangar_capacity` and `sdgo_core`, then run against a locally cached SQL Server image:
  ```powershell
  python tests/run_hangar_capacity_sql_test.py --build-dir "D:/Source/build" --config Release --work-root "D:/Source/buildwork/hangar-capacity-sql" --image "<local-sql-image>"
  ```
  See the [native contract](investigations/hangar-capacity-native.md) for the 1200-slot boundary, packet/adapter ABI and symbol checks.
