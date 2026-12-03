# Holiday and birthday gifts

[简体中文](calendar-gifts.zh-CN.md) · [Back to the feature index](../README.md) · [Mod Manager](mod-manager.md)

Calendar gifts is a Manager-run scheduler that delivers unit and item gifts into players' native in-game **Storage** page on holidays, registered birthdays, and custom dates. It creates fresh rewards without transferring another player's inventory, requires no game executable or archive patches, and **requires zero WorldServer or client restarts**.

## Built-in holiday defaults (14 festivals)

Automatic delivery starts disabled. A new workspace pre-seeds **14 editable holidays** plus a default birthday rule:

- **7 traditional & national holidays**: New Year's Day, Spring Festival, Qingming, Labour Day, Dragon Boat Festival, Mid-Autumn Festival, and National Day (one currently unowned unit per festival per year).
- **7 seasonal & celebratory dates**: Valentine's Day (Feb 14), International Women's Day (Mar 8), Children's Day (Jun 1), Halloween (Oct 31), Christmas Eve (Dec 24), Christmas (Dec 25), and New Year's Eve (Dec 31). Christmas Eve and Christmas have independent switches.
- **Birthday rule**: One currently unowned unit in each of 12 tiers (`C`, `CS`, `CR`, `B`, `BS`, `BR`, `A`, `AS`, `AR`, `S`, `SS`, `SR`), with `AU`, `BU`, and `CU` optionally selectable. Exhausted tiers fall back to higher rarity then lower rarity within the same base rank without repeating models in one bundle (or skip if exhausted).
- **Schedule defaults**: UTC+08:00 (`480` minutes) and up to `7` days of downtime recovery. First activation starts on the server's current date and never retroactively grants earlier events.

Existing workspaces preserve their own rules; click **`补充常见节日`** (shown as **`补充常见节日（N 项）`** when missing presets exist) under **`节日与指定日期`** and then **`保存通用规则`** to add any newly introduced presets.

## Manager workflow

Open **SDGO Mod Manager → 服主工具 → 节日与生日赠礼** (Holiday and birthday gifts):

1. **Setup locations**: Expand **`第一步：设置配置文件与游戏／服务器路径`** (Step 1: Set config file & game/server paths) / **`工作目录与配置文件路径（点此修改）`** (Working dir & config file paths — click to edit), choose a private **`本服日期赠礼配置目录`** (kept outside any distributable Mod folder) and **`本服 WorldServer.ini`**. Optionally select legacy JSON backups (**`旧生日登记表 JSON 备份（可选）`** and **`旧生日发放记录 processor_state.json（可选）`**) if migrating from an older scheduler. Click **`保存位置设置`** (Save locations).
2. **Configure schedule & general rules** (saved with **`保存通用规则`**):
   - **`本服运行`**: Check **`启用日期赠礼`** (Enable calendar gifts), set **`时区：相对 UTC 的分钟数（北京时间为 480）`**, and **`停机后最多补发天数`** (`0–31`). Use **`停止后台任务`** if you need to pause the background worker before changing directories.
   - **`生日默认规则`**: Check **`启用生日赠礼`**, choose how **`2 月 29 日生日`** behaves in non-leap years (Feb 28, Mar 1, or leap years only), pick **`机体赠礼`** mode (`一台未拥有机体`, `每个等级一台未拥有机体`, `指定未拥有机体`, or `仅送道具`), expand **`可选等级与回退`**, or use **`查找服务器中的机体或道具`** + **`加入礼物`**.
   - **`节日与指定日期`**: Edit any of the 14 preset holidays, click **`补充常见节日`** (**`补充常见节日（N 项）`**) to add missing presets, or click **`添加指定日期活动`** for recurring (`MM-DD`) or one-time (`YYYY-MM-DD`) events targeting all players or a private player group.
3. **Register birthdays & private groups** (saved with **`保存私人名单`**):
   - Use the **4-step birthday quickstart** below, or migrate existing rosters via **`从旧生日登记表导入（保留已有登记）`** and **`导入旧生日发放记录，防止迁移后重发`**.
4. **Preview, save, and start (zero restart)**:
   - Under **`发放前预览`**, pick a date and player and click **`预览发放结果`** (Preview delivery results) to verify what would be sent without writing to the database.
   - In the bottom save bar, click **`保存通用规则`** (Save generic rules), **`保存私人名单`** (Save private roster), or **`保存全部并重启后台任务`** (Save all and restart background task). No WorldServer or client restart is needed; check deliveries anytime under **`最近发放` → `查看本服发放记录`** (View server delivery records).
   - To share non-private holiday templates with another server, click **`导出通用规则（不含本服生日）`** under **`分享通用规则`** (downloads `calendar-gift-rules.json` with automatic delivery off and all birthdays/private groups stripped).

### 4-step birthday registration walkthrough

1. Under **`本服生日与玩家分组`**, enter the player's in-game name in the search box and click **`按玩家名字查找`** (Search by player name), then select the matching player from the dropdown.
2. Enter their birthday in `MM-DD` format (for example `05-20`) under **`生日（月-日）`** and click **`加入本服生日`** (Add to server birthdays).
3. *(Optional)* To include the player in a custom group (e.g., `vip` for anniversary events), type a lowercase group code, click **`建立本服玩家组`** (Create private group), select that group, and click **`把上方选中的玩家加入分组`** (Add selected player to group).
4. Click **`保存全部并重启后台任务`** in the bottom save bar so the new birthday and group take effect immediately.

## Troubleshooting

- **Manager must stay open for scheduled deliveries**: Manager supervises task start, health checks, and recovery; closing Manager pauses scheduling until reopened (players can still claim already-delivered Storage gifts while Manager is closed).
- **Empty audience or full hangar**: Empty groups never crash the worker. Players with a full hangar simply free a slot before claiming from native Storage.
- **Unowned check scope**: Checks hangar units, unclaimed permanent units in native Storage, and units currently held by the friend-gift module. Eligible units must have an active permanent-unit reward definition on the server.
- **Migration from legacy birthday scripts**: Stop the old birthday script first and import its `processor_state.json` via **`导入旧生日发放记录，防止迁移后重发`** so players do not receive a duplicate birthday bundle in the migration year.

## Technical details

- **Single-transaction receipts & crash safety**: Delivery receipts and native Storage inserts share one SQL transaction in `sdgo_calendar_gifts`. A failed bundle rolls back completely, and lost commit acknowledgements recover via existing `(event_id, year, account_id)` receipts rather than sending duplicates. Editing the date or rewards of an already-delivered event never triggers a second delivery for that year.
- **Database permissions & triggers**: Existing native triggers and their permissions stay authoritative (for example, servers running collection-capsule transaction triggers require the WorldServer INI's SQL login to retain transaction-observation permissions). Missing permissions halt startup cleanly without auto-granting server privileges.
- **Lunar calendar data (2025–2040)**: Lunar festivals and Qingming use bundled offline data derived from the [Hong Kong Observatory's Gregorian–Lunar conversion tables](https://www.hko.gov.hk/tc/gts/time/conversion.htm) covering 2025–2040; fixed Gregorian holidays have no year limit.
- **Privacy separation**: Generic rules (`calendar-gift-rules.json`) exclude account IDs, birthdays, private groups, group-targeted events, diagnostics, and receipts. Database credentials stay in the local `WorldServer.ini`.
