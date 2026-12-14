# Hangar manager

[简体中文](hangar-manager.zh-CN.md) · [Back to the feature index](../README.md)

![Duplicate-unit exchange preview and cancellation](hangar-manager-demo.webp)

`hangar_manager` adds **`一键整理`** (Sort) and **`重复兑换`** (Exchange duplicates) buttons directly on the game's **`机体管理`** (Unit management) page, next to the native lock and dismantle controls. There is no separate window, overlay or hotkey, and **SDGO Mod Manager** does not need to stay open while playing.

| Item | Details |
|---|---|
| Who configures it | **Owners** install the server channel once; **players** enable the client Mod and set preferences |
| Where | Client (`hangar_manager`) + Server channel (**`机库整理与批量回收服务端`**) |
| Effect | Sorts all units on the server, batch-exchanges duplicate units for GB or EXP capsules, and batch-cleans duplicate/owned-unit blueprints for GB |

## Owner setup: install the server channel

Sorting and GB batch exchange run inside a server-side SQL transaction, so the server owner installs the server channel first (no WorldServer restart required):

1. Open **SDGO Mod Manager** and click **`我是服主：显示服主工具`** (I am the owner: show owner tools) if **`服主工具`** (Owner tools) is collapsed.
2. Open **`服主工具`** -> **`机库整理与批量回收服务端`** (Hangar sort & batch recycle server).
3. Choose the server INI that contains **`DB Game`**, **`DB Member`**, and **`DB StoreBilling`** on the same SQL instance, then click **`保存位置设置`** (Save path settings).
4. Click **`检查服务端`** (Check server) to verify the database layout, then click **`安装或更新服务端`** (Install or update server).
   - It takes effect immediately without restarting WorldServer, and normal native mail keeps working.
   - To uninstall later, click **`卸载服务端整理与回收通道`** (Uninstall server sort & recycle channel) — the original mail procedure is restored while the audit history table is preserved.
5. Distribute the client package containing `hangar_manager` (included in the Full framework package, or importable via **`导入功能扩展包`** (Import Feature Pack) in Manager).

## Player setup & settings

Players receive the Mod with the server owner's client package or update, or by importing the overlay via **`导入功能扩展包`** (Import Feature Pack) in Manager:

1. Open **SDGO Mod Manager**, select your client under **`当前目录`** (Current Directory), and open **`游戏功能`** (Game features).
2. Make sure **`机库整理与回收 · 客户端`** (Hangar sort & recycle · Client) is enabled, then click **`设置`** (Settings).
3. Adjust your preferences (also toggleable directly inside the in-game **`重复兑换`** view):
   - **`每种机体至少保留份数（台，1–20）`** (`KeepCopies`, `1–20`, default `2`, in-game button **`保留: N台`**): minimum copies to keep per unit number.
   - **`包含高等级未锁机体（优先保留最高等级）`** (`IncludeHighLevel`, default off, in-game button **`含高等级: 关/开`**): when enabled, unlocked higher-level duplicates are also eligible for exchange while always retaining the highest-level copies up to `KeepCopies`; locked, sortie, deck, and rental units remain protected.
   - **`回收后整理机库`** (`SortAfterExchange`, default on): automatically sort movable units after an exchange finishes.
4. Click **`保存设置`** (Save settings) and restart the game.

## In-game usage

### Sort your hangar

1. Open the native **`机体管理`** (Unit management) page and click **`一键整理`** (Sort).
2. The page displays **正在服务器整理** during a sort. Stop cancels unsent steps. A submitted sort continues to refresh until its result arrives or the connection fails.
3. The server sorts all units by grade (`S/A/B/C`), sub-rank, unit ID, acquisition time and instance ID (changing slot numbers only; locks, sortie units, decks and training remain intact) and refreshes the hangar in place without requiring re-login.

### Exchange duplicate units

1. On **`机体管理`**, click **`重复兑换`** (Exchange duplicates).
2. Choose **`预览换 GB`** (Preview for GB) or **`预览换经验胶囊`** (Preview for EXP capsules) to inspect the candidate list.
   - Copies are grouped by unit number (different paint variants share the same unit number; lock any copy you want to keep).
   - Locked, sortie, deck, and rental units are never exchanged. Trained / higher-level unlocked units are also skipped by default unless **`含高等级: 开`** (`IncludeHighLevel`) is enabled, in which case the highest-level copies up to `KeepCopies` are kept.
3. Click **`确认兑换`** (Confirm exchange), verify the list and counts, then click **`再次确认兑换`** (Confirm exchange again). Two confirmations are required before anything is exchanged.
   - **GB batch exchange** runs in one transaction. After confirmation you see the number exchanged and the refresh progress. If the exchange succeeded but the refresh failed, sign in again to check the hangar and balance. Do not submit the exchange again.
   - **EXP capsule exchange** uses the native per-unit dismantle flow and also refreshes in place without requiring re-login. Click **`停止后续请求`** (Stop remaining requests) at any time to halt subsequent requests (already confirmed steps remain final).
   - Click **`返回机库`** (Return to hangar) or leave the page at any time before the second confirmation to cancel the preview and restore the native buttons.

## Duplicate blueprint cleanup (owner maintenance)

Inspired by [孤独的厨二](https://space.bilibili.com/17327084), the **`机库整理与批量回收服务端`** panel also includes **「重复设计图一键清理」** once the server channel is installed:

1. Select the target account/pilot and choose a cleanup filter (`仅清理重复设计图（保留 N 张）`, `仅清理已拥有永久目标机体的设计图`, or `两者合并`).
2. Click **`预览清理清单`** to inspect each blueprint, whether the account already owns a permanent copy of `OutUnitID`, the exact card counts, and `RepayPoint` GB refund.
3. Click **`确认清理`** and confirm the dialog. The SQL stored procedure `dbo.sdgo_mod_CleanupBlueprints` locks the account, re-verifies the exact candidate count and GB refund, deletes through native `dbo.sp_DeleteUserMixTreeItem`, logs every row to `sdgo_mod_HangarBlueprintDeleteAudit`, and credits `tbls_AccountPocket.f_GP` atomically.

## Reward preview rules (`units.tsv`)

The client reads `sdgo/mods/hangar_manager/units.tsv` only to render the preview list (actual rewards always come from the server's `tbl_UnitGradeInfo` and native dismantling). Explicit unit rows take priority; imported units from `unit_catalog` are supplemented automatically when their native grade matches an unambiguous row.

Example `units.tsv` rows (tab-separated):

```tsv
# unit_id	rank	subrank	GB	item_category	item_amount	name	item_name (UTF-8)
10001	2	2	600	2220008	5	Gundam	经验胶囊 200 (Full)
10002	3	2	1200	2220008	9	Full Armor Gundam	经验胶囊 200 (Full)
```

## Technical details

- **Owner rule export & standalone install:** Server owners can refresh `units.tsv` read-only from the database with `python export_hangar_rules.py --server-ini "D:\Server\StoreServer.ini" --output units.tsv` (requires `pyodbc`, or use `--snapshot` for table JSON). Standalone client packages can also install via `powershell -ExecutionPolicy Bypass -File install_hangar.ps1 -GameDir "D:\Games\SDGO"` (`-RefreshRules` updates `units.tsv`). Supported client: `GOnline-54BE1568-00C97000`.
- **Confirmation and refresh**. The client tracks server acknowledgements separately from slot pages and the balance. New page replies extend the wait. After at least 20 seconds without page progress, the client can request outstanding pages again. Both page and balance recovery are limited to two rounds. Empty replies lack page numbers, so the client verifies every retained unit instance before clearing stale slots. Retries only read data.
- **Capacity safety & SQL guard:** Sorting updates only `tbl_UserUnits.UserUnitSlotNumber` and expands registered capacity in 6-slot blocks up to `6000` (preventing native login slot-writer overflow when imported units exceed `24 + ExpandSlotCount`). The server installer also adds a deletion guard trigger rejecting any SQL `DELETE` statement spanning more than one `AccountNumber` and logging full deleted unit rows plus bounded SQL session/app/host metadata to a dedicated audit table within the caller's transaction.
- **Dismantle warning dimmer guard (`1323.uir`):** Also guards `CServiceModalIndexingPopup::InitUnitDestroyDlg` and `OnUIEvent` so the native black `BGIcon` overlay never remains stuck on screen when pushing the confirmation modal fails or aborts early.
- **Item exchange protocol:** Uses native dismantle `0x06D2` (19 bytes; reward `1` = GB, `2` = item) and detail `0x078B` (14 bytes) addressed by `UserUnitNumber`.
- **Developer settings (`mod.ini`, shown under `开发者选项`):** `RequestIntervalMs` (`150`, `50–10000`), `ReplyTimeoutMs` (`10000`, `1000–60000`), `MaxSlots` (`6000`, `1–65535`; legacy default `1200` is automatically upgraded to `6000`), `RulesFile` (`units.tsv`).
- **Build & test:**
  ```powershell
  cmake -S . -B build/hangar -G "Visual Studio 17 2022" -A Win32
  cmake --build build/hangar --config Release
  ctest --test-dir build/hangar -C Release --output-on-failure
  ```
  Native mouse replay uses `-DSDGO_HANGAR_NATIVE_HOST="D:/Games/SDGO/GOnline.exe"` and the `hangar_native_input_replay` test.
