# Collection capsule

[简体中文](collection-capsule.zh-CN.md) · [Back to the feature index](../README.md)

When installing or upgrading on SQL Server 2016 or later, the catalog triggers now read their own session's transaction ID without a server-wide grant. SQL Server 2014 continues to use its existing transaction lookup permission.

Collection capsule adds an independently configurable activity capsule machine to the game's native **`活动扭蛋机`** (Activity capsule) page. It helps players complete their unit collection first and refill missing units afterward—without consuming any owned units.

- **Who configures it:** The server owner sets prices, quotas, posters, and exclusions in **SDGO Mod Manager** and distributes the exported `player\` package. Players install the player package and draw directly in game.

## Two-tier draw rules

By default, the machine costs **100,000 GB** per draw and allows **15 successful draws per account per week** (usable all at once, resetting Monday `00:00` in the configured timezone).

Each draw runs in two tiers:

1. **Tier 1 — Complete the catalog:** Selects a permanent level-1 base/initial form that the account has not yet unlocked in the collection catalog.
2. **Tier 2 — Refill the hangar:** Once every eligible unit family is unlocked, selects an unlocked family that is currently missing from **both** the player's permanent hangar and **`保管库（礼物箱）`** (Storage / Gift box).

Within the active tier, the server rolls rank first using **C 35% / B 30% / A 20% / S 15%**, then picks uniformly among eligible units of that rank:

- If a rank has no eligible candidates in the active tier, that rank is removed and the remaining rank weights are renormalized (the number of units in a rank does not change its rank weight).
- Non-ownable post-transform forms are never awarded; drawing an initial form grants its entire transform chain.
- **Full native refund on failure:** A draw only consumes quota when its prize commits to **`保管库（礼物箱）`** (Storage / Gift box). If every eligible family is unlocked and already held or pending (SQL `3` -> wire `6039`), if the weekly/daily quota is reached (SQL `6006` -> wire `6040`), or if delivery metadata or database work fails, the native prepayment is refunded in full (net charge `0`), and `ui_localization` displays clear Chinese prompts (`当前可抽取的机体已全部集齐（未扣费）。` / `本周期活动扭蛋抽取次数已达上限（未扣费）。`).
- **Encyclopedia hints:** Units currently available in the collection machine display a **`收藏扭蛋（活动扭蛋页）`** (Collection capsule) acquisition note in the encyclopedia (**`机体一览`**).

## Player in-game guide

1. **Install the player package:** Close the game client, double-click **`Install-Client.cmd`** inside the `player\` folder provided by your server owner, and select the game folder containing `GOnline.exe`. (To uninstall later, close the client and run **`Uninstall-Client.cmd`**.)
2. **Draw in game:** Start the game normally, open the **`活动扭蛋机`** (Activity capsule) page, and find the collection capsule poster (Manager and the included `README.txt` list the exact page and slot).
3. **Claim from the gift box:** Won units arrive in your native **`保管库（礼物箱）`** (Storage / Gift box) as permanent level-1 initial forms. Pending prizes already count as unlocked and held, so you will not draw duplicates before claiming. If your hangar is full, make room and claim later.

## Server owner guide in Manager

Open **SDGO Mod Manager**, expand **`服主工具`** (Owner tools), and select **`收藏扭蛋`** (Collection capsule).

### 1. Paths, prices, and quotas

1. Expand **`第一步：设置配置文件与游戏／服务器路径`** (Step 1: Set config file & game/server paths; labeled **`工作目录与配置文件路径（点此修改）`** once configured), fill in **`目标 WorldServer 配置文件`** (Target `WorldServer.ini`), **`配套客户端目录（本机安装目标）`** (Matching local client folder), and **`配套完整框架包或服主工具包目录`** (Matched full framework or owner toolkit folder), optionally pick a custom **PNG** poster background of at least **361×322** pixels in **`活动海报底图 PNG（至少361×322，自动添加价格与次数）`** (leave blank to use the bundled default), then click **`保存位置设置`** (Save location settings).
2. Under **价格、限额与海报规则** (Price, limits & poster rules):
   - Set **`每次价格（GB）`** (Price per draw, default `100000`).
   - Set **`每周期成功次数（0 为不限次）`** (Successful draws per period, default `15`; `0` = unlimited).
   - Set **`周期时区（UTC 分钟偏移，北京时间填 480）`** (Cycle timezone UTC offset in minutes; enter `480` for Beijing time) and **`次数重置周期`** (**`每周一重置`** weekly on Monday, **`每日零点重置`** daily at midnight, or **`不限次`** unlimited).
   - Click **`保存价格与限额`** (Save price and limits). Saving rules alone does not update the live server—you must regenerate and reinstall matched resources in the next step.

### 2. Generate, check, and install

Run the buttons in **`生成、检查与安装`** (Generate, check, and install) in order:

1. Click **`生成 / 更新配套资源`** (Generate / update matched resources). Manager preserves all existing ordinary/custom capsule machines and embeds the current price and limit onto the poster.
2. Close your local game client, then click **`检查安装条件`** (Check install prerequisites) to verify paths, binaries, and database connectivity without writing anything.
3. Stop the target **WorldServer**, then click **`安装 / 更新目标 World`** (Install / update target World) and **`安装 / 更新本机客户端`** (Install / update local client).
   *(If upgrading an older database from legacy history rules, click **`更新为图鉴规则（无需重启）`** to migrate SQL in place without restarting World.)*
4. Restart WorldServer, click **`导出玩家包`** (Export player package) to save `SDGO-CollectionCapsule-Player.zip`, and distribute it to players.

To temporarily enable or disable the machine later without erasing catalog unlocks or pending prizes, toggle **`收藏扭蛋 · World 服务端`** (Collection capsule · World Server) on the WorldServer card in Manager and restart WorldServer.

### 3. Live exclusion list & encyclopedia hints

In the **`除外名单`** (Exclusion list) section:

1. Enter one unit ID per line with an optional note (see the example below). Listing **any** form in a transform chain removes the whole unit family from the collection machine without affecting ordinary capsules, the shop, owned hangars, or pending prizes in **`保管库（礼物箱）`** (Storage / Gift box).
2. Click **`预览影响`** (Preview impact) to see which drawable units will be removed and how many remain.
3. Click **`保存除外名单`** (Save exclusion list). **Changes take effect immediately on the target WorldServer with no rebuild and no server restart.**
4. Saving automatically refreshes your local client's encyclopedia hints if the game is closed. If the game was running, close it afterward and click **`同步图鉴说明`** (Sync encyclopedia hints), then publish your ordinary content update so players see the updated notes.

### 4. Multi-form imported units

Single-form imported units (with no transform chain) join the pool automatically once installed with permanent gift metadata. If you import an ambiguous reciprocal multi-form unit family, click **`登记导入机体的初始形态`** (Register imported unit's initial form) and select its `sdgo.unit-family` JSON file (after the units exist in the database), then regenerate matched resources. Until registered, you can quarantine an unfinished family in the exclusion list so other draws keep working.

For ordinary capsule setup and unit imports, see the [Capsule catalog](https://github.com/crabsatellite/SDGO-Mod-Framework/blob/master/docs/capsule-catalog.md), [Unit import](https://github.com/crabsatellite/SDGO-Mod-Framework/blob/master/docs/unit-import.md), [Acquisition sources](https://github.com/crabsatellite/SDGO-Mod-Framework/blob/master/docs/acquisition-sources.md), and [SDGO Mod Manager](https://github.com/crabsatellite/SDGO-Mod-Framework/blob/master/docs/mod-manager.md) guides.

## Concrete examples

### Exclusion list example

```text
10008 not yet released
29012 event reward only
```

Saving is safely rejected without modifying the database if an ID does not exist in `tbl_Units` or if the exclusion list would leave zero drawable units.

### Example: register a fictional two-form training unit

This metadata-only `sdgo.unit-family` v1 file assumes fictional forms `29011` and `29012` are already installed on both sides and transform reciprocally, with only `29011` as the independently ownable root:

```json
{
  "protocol": "sdgo.unit-family",
  "protocol_version": 1,
  "installable": true,
  "package_id": "example.training.two-form",
  "family": {
    "root_form": "base",
    "forms": [
      {"id": 29011, "key": "base", "transform_target": 29012},
      {"id": 29012, "key": "alternate", "transform_target": 29011}
    ]
  }
}
```

Save this as `family-a.json` and load it via **`登记导入机体的初始形态`** (or via CLI / unit importer transaction). Example IDs are placeholders—always use your actual installed form IDs. (`protocol_version` belongs to `sdgo.unit-family`, distinct from `schema_version` in client `definitions.json`.)

## Technical details

- **Distribution boundary:** Server uses `collection_capsule` + SQL schema; client uses shared six-table `capsule_catalog` (`SDGO_CAPSULE_REGISTRY_6TABLE_V2`, `SDGO_COLLECTION_ACQUISITION_V1`). Always deploy `server-package\` and `player\` from the same `build-kit` output. Poster copy must describe both tiers (recommended footer: *"Complete the catalog · Then refill the hangar"*). Default internal `MachineID` is `990001` (developer setting; must match SQL and client registry).
- **Minimal unlock baseline (`CatalogUnlocks`):** Because the native client encyclopedia derives collection status from the live hangar, the Mod maintains a minimal `(Account, UnitID)` set seeded from permanent units (`TimeLimit=0` and `RunOut=0`) and pending permanent rows in **`保管库（礼物箱）`** (Storage / Gift box), updated atomically in the draw, permanent-unit, and gift transactions without storing draw timestamps or legacy `Seen`/`Coverage`/`DrawLog` tables.
- **Root resolution (`0220.gdt`):** Stock reciprocal families are resolved from enabled entries in client `0220.gdt` cross-checked against all six unit tables and the server transform graph (all 28 ambiguous stock families resolve cleanly without hardcoding). Imported multi-form declarations are written via `owner.collection_capsule.deployment.register_unit_family(db, declaration, in_transaction=True)`.
- **Live exclusion automation:** `owner.collection_capsule.exclusions.read(db)` and `replace(db, entries, dry_run=False)` wrap the read-only `sdgo_collection_capsule.EligibleRoots` procedure used for both draws and encyclopedia hints.
- **CLI workflow (`tools/collection_capsule.py`):**

```powershell
cmake --build build --config Release
python tools/collection_capsule.py export --server-ini D:\SDGO\Server\World\WorldServer.ini --out D:\SDGO\CollectionCapsuleWork\public-snapshot
python tools/collection_capsule.py build-kit --snapshot D:\SDGO\CollectionCapsuleWork\public-snapshot --client D:\SDGO\Client --out D:\SDGO\CollectionCapsuleWork\collection-capsule-kit
python tools/collection_capsule.py install-server --package D:\SDGO\CollectionCapsuleWork\collection-capsule-kit\server-package --server-ini D:\SDGO\Server\World\WorldServer.ini --check-only
python tools/collection_capsule.py install-server --package D:\SDGO\CollectionCapsuleWork\collection-capsule-kit\server-package --server-ini D:\SDGO\Server\World\WorldServer.ini
python tools/collection_capsule.py register-family --server-ini D:\SDGO\Server\World\WorldServer.ini --unit-family D:\SDGO\UnitPackages\family-a.json
python tools/collection_capsule.py disable --server-ini D:\SDGO\Server\World\WorldServer.ini --machine-id 990001
```

- **Developer tests:**

```powershell
python -m unittest discover -s tests -p "test_collection*.py" -v
ctest --test-dir build -C Release -R "^collection_capsule_offline$" --output-on-failure
```
