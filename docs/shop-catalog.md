# Shop catalog manager

[简体中文](shop-catalog.zh-CN.md) · [Back to the feature index](https://github.com/crabsatellite/SDGO-Mod-Framework/blob/master/README.md)

![Shop catalog: create an offer, adjust its price and save the draft](shop-catalog-demo.webp)

Server owners use the **`商城商品`** (Shop catalog) panel in SDGO Mod Manager to add, search, edit, list, unlist, retire, and restore their own native shop offers. Players keep browsing and buying in the original in-game shop—no Manager or Python is needed on player machines. Chinese sale-option labels and rental text come from the sibling [shop labels fix](shop-labels.md).

## Installed default presets

![Five default presets and their editable sale options](shop-default-presets.webp)

After installing the server shop component, binding an empty shop workspace and `WorldServer` in Manager for the first time automatically creates and lists **five editable presets**: a permanent unit, a rental unit, an operator, a blueprint, and a consumable. No example file or script is needed.

Each preset copies an existing visible single-item offer from your server's stock—keeping its real price, `GB`/`MB` currency, validity or quantity, and native eligibility/gifting template—and allocates its own managed IDs. Source offers stay untouched. If any of the five source types is missing from the target shop, initialization fails before any SQL is written so no half-initialized catalog is left behind.

| Built-in offer name | Source selected in the destination shop |
| --- | --- |
| 预设·永久机体 (permanent unit) | An existing permanent-unit offer, retaining price, currency, and permanent validity |
| 预设·租赁机体 (rental unit) | An existing rental-unit offer, retaining price, currency, and rental days |
| 预设·副官 (operator) | An existing operator offer, retaining price, currency, and quantity/validity |
| 预设·设计图 (blueprint) | An existing blueprint offer, retaining price, currency, and quantity/validity |
| 预设·消耗品 (consumable) | An existing ETC/consumable offer, retaining price, currency, and quantity/validity |

These presets are ordinary editable offers: rename, reprice, unlist, or retire them in the panel, save, and apply. Non-empty workspaces keep their existing offers untouched.

## Step-by-step Manager workflow

1. **Setup**: Open **`商城商品`** (Shop catalog) in Manager. Expand the top **`第一步：设置配置文件与游戏／服务器路径`** (Step 1: Set config file & game/server paths) / **`工作目录与配置文件路径（点此修改）`** (Working dir & config file paths — click to edit) card and fill in:
   - **`商城配置目录（首次空目录自动上架默认商品）`** (Shop workspace folder; leave empty on first bind to auto-list the 5 presets)
   - **`WorldServer 目录`** (WorldServer folder; reads database settings from its local `WorldServer.ini`)
   - **`客户端目录（显示标签更新）`** (Optional client folder; must already have shop labels and shop localization Mods installed)
   - *(Optional developer field)*: Click **`开发者选项`** (Developer Options) in the bottom-left sidebar to reveal **`演示模式（仅测试时填 1）`** (Demo mode; enter `1` for testing only).
   Click **`保存位置设置`** (Save locations). On a new empty workspace, all five presets appear listed automatically.
2. **Add or edit offers**:
   - To edit an existing offer (or preset), select it in the 50-per-page list (search works across the entire workspace), update **`中文商品名称`** (Chinese product name), **`中文销售标签`** (Chinese sale label), **`售价`** (Price), **`币种`** (Currency: `GB` or `MB`), **`数量 / 租赁天数`** (Quantity / rental days), and **`上架`** (Listed), then click **`保存商品`** (Save offer).
   - To add a new offer, pick the registered target item in the native item dropdown (click **`刷新物品目录`** to reload), enter a **`新商品中文名称`** (New offer Chinese name; must contain at least one Chinese character, and may include model codes like `MSA-001`), and click **`新增商品`** (Add offer).
   - Use **`删除商品`** (Retire offer) to unlist an offer while keeping its ID and purchase history, or **`恢复商品`** (Restore offer) to bring it back.
   - **Operator handoff**: When managed operators from **`副官与能力`** are marked for sale, the **`副官商品草稿`** (Operator offer drafts) card appears at the top. Click **`创建未上架商品草稿`** (Create unlisted offer draft) or **`打开商城商品`** (Open shop offer) to review its prefilled name, price, and validity before saving.
3. **Apply to server (live, no restart required)**: Click **`应用到游戏`** (Apply to game) and confirm. Changes are written in a live SQL transaction—**WorldServer does not need a restart**. If you edited or added Chinese names/labels and use shop localization search, click **`更新中文检索`** (Update Chinese search) to refresh the guarded search index and aliases without touching prices or drafts.
4. **Publish to players**:
   - Click **`导出玩家更新包`** (Export player update package) to download `SDGO-shop-client-update.zip`, or distribute the updated client display files through your regular owner profile update.
   - Updated players restart their client and open the native shop to buy on the new terms.

Use **`导出配置`** (Export config) and **`导入配置`** (Import config) to exchange `shop.json` within the same catalog workspace without credentials or local paths.

When a client folder is configured, successful application also writes acquisition data for visible unit and blueprint offers (distinguishing purchases from rentals and removing unlisted offers) so players with [unit acquisition sources](https://github.com/crabsatellite/SDGO-Mod-Framework/blob/master/docs/acquisition-sources.md) enabled can see them in the encyclopedia.

## Large catalogs and identity capacity

![Large-catalog paging, whole-catalog search and draft editing with neutral demonstration data](shop-catalog-capacity.webp)

Catalog files and generated display profiles each use a **32 MiB byte budget**, allocating memory for actual entries rather than a shared 256-offer quota. Players keep native shop paging, buying, and gifting without needing extra hangar slots.

New offers fill the managed ID range first, then free product IDs in the same native tab and free SKU suffixes under the same prefix. Native, hidden, retired, and unstocked client product IDs remain reserved. Expanded catalogs require matching Manager, server `shop_catalog`, client `shop_localization`, and `shop_labels` versions; Manager checks compatibility before applying or exporting.

## Example: sell an already registered Training Unit

Assume a fictional unit and its permanent item category are already applied to the same database with matching client icons. (Authors who want JSON draft templates can also see [the shop authoring templates](https://github.com/crabsatellite/SDGO-Mod-Framework/tree/master/examples/shop).)

1. Click **`刷新物品目录`** (Refresh item catalog), pick the unit's item category, enter `"训练机使用权"`, and click **`新增商品`** (Add offer).
2. Set label `"永久"`, price `1000`, currency `GB`, `validity=1`, leave **`上架`** unchecked, and click **`保存商品`**.
3. Click **`导出配置`**, edit that product's `price` to `1200` in the JSON while keeping `catalog_id`, `key`, `product_id`, `item_id`, `template_id`, and `category_id` intact, and reimport with **`导入配置`**. (Keep all other existing products in a full JSON import—omitted offers are retired with their IDs preserved.)
4. Check **`上架`**, click **`保存商品`**, then **`应用到游戏`**, and distribute the updated client package via **`导出玩家更新包`**.

## Troubleshooting

- **Missing Chinese text**: Every new or edited offer requires at least one Chinese character in both its name and sale label. Fill missing Chinese fields on legacy offers before editing or applying.
- **Zero price**: Prices must be positive integers; the native shop hides zero-price options.
- **No valid preset source on first bind**: Verify the server has at least one visible single-item offer for each of the five types (permanent unit, rental unit, operator, blueprint, consumable).
- **External modification conflict**: If another tool edited managed SQL rows externally, Manager refuses to overwrite them and rolls back the transaction.
- **Localization search not finding new offers**: Run **`更新中文检索`** after **`应用到游戏`**, and ensure the client has the [shop localization Mod](https://github.com/crabsatellite/SDGO-Mod-Framework/blob/master/docs/shop-localization.md) installed.

## Technical details

### First standalone server installation and uninstall

When installing the standalone server shop package, stop `WorldServer` and run from the extracted package root using the bundled empty catalog example:

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File .\Install.ps1 -Target "D:\Server\WorldServer" -ConfigFile .\payload\shop_catalog\catalog.example.ini
```

Add `-DeferActivation` when installing to a running `WorldServer` for the first time (only creates an absent `catalog` directory; DLL activation waits for the next normal restart, while the helper can apply offers immediately).

To uninstall completely, stop `WorldServer` and run:

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File .\Install.ps1 -Target "D:\Server\WorldServer" -Uninstall
```

Uninstalling retires offers owned by this catalog first and restores backups while keeping the shared framework and other Mods intact.

### Runtime architecture, schema, and SQL boundaries

- **WorldServer module** (`548A86E3-0010C000`): Starts disabled until configured; reads connection settings from `WorldServer.ini` and applies only its own single-item offers in a transaction without modifying accounts, balances, inventory, or purchase history.
- **Currency & validity**: `GB` maps to native currency `1` (GP), `MB` to `2` (GC). Permanent units use `validity=1`; rentals use rental days; consumables follow native quantity/validity.
- **Schema & IDs**: JSON uses `schema_version=1`; native profiles use `Schema=1`. Product IDs use offsets `1..9999` in the template's tab; SKUs preserve the template prefix with a nonzero five-digit suffix. Type `0x23` display records allocate free keys only in `210001..260000`, skipping keys occupied by other tables.
- **SQL transaction & computed columns**: Input rows stage into a temp table matching the destination database's collation and execute a reusable ownership-guarded transaction body (avoiding huge `NOT IN` lists). Native computed columns and UDFs are preserved by updating underlying subitems and verifying parent quantity, validity, price, and currency in the same transaction.
- **Native list & verification**: Native replies remain 8 products and 24 options per page. Read-only GameTest `pages.shop.catalog` previews buy/gift dialogs without purchasing; real purchase verification uses `OwnerPurchaseAssertions` (`pages.shop.purchase`) with isolated SQL before/after inventory checks and relogin persistence (see [native testing guide](https://github.com/crabsatellite/SDGO-Mod-Framework/blob/master/docs/game-test.md)).
