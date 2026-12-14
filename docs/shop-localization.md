# Shop localization and Chinese search

[简体中文](shop-localization.zh-CN.md) · [Back to the feature index](../README.md)

`shop_localization` translates shop product names, descriptions, sale options, activity capsule rewards/dropbox/MyRoom item views, Storage (`CServiceCubbyholeBox`) General and Gift tab item names, and unit-preview titles across the shop, capsule, and paint pages (including training units) into Simplified Chinese, and adds Chinese keyword search in the shop. Hangar duplicate-exchange lists and fixed captions from other Mods share the same Chinese names.

Prices, currencies, durations and billing never change (rental/permanent labels are handled by [shop rental and Chinese option fix](shop-labels.md); Thai controls and long system prompts use [Chinese native interface text](ui-localization.md); custom unit, weapon and skill names/descriptions travel with their custom-unit content packages).

| Item | Details |
|---|---|
| Who configures it | **Players** toggle switches & restart; **owners** run **`更新中文检索`** once for Chinese search |
| Where | Client (`shop_localization`) + **`服主工具`** -> **`商城商品`** (for server search index) |
| Effect | Translates stock shop/unit/option text and enables Chinese shop search with rank & payment filters |

## Client settings

Players receive `shop_localization` with the server owner's client package or update (or import its overlay via **`导入功能扩展包`** (Import Feature Pack) in Manager).

1. Open **SDGO Mod Manager**, select your client under **`当前目录`** (Current Directory), and go to **`游戏功能`** (Game features).
2. Make sure **`商城中文汉化`** (Chinese shop localization) is enabled, then click **`设置`** (Settings).
3. Adjust the five switches (all on by default):
   | Manager label | What it translates / enables |
   |---|---|
   | **`汉化商品与机体名称`** | Product names, unit-preview titles, and unit names in hangar exchange lists |
   | **`汉化商品说明`** | Shop product descriptions (retaining paragraph breaks, battleship notes and usage limits) |
   | **`汉化商城选项`** | Sale options inside buy and gift dialogs and confirmation pages |
   | **`汉化本地 Mod 界面提示`** | Fixed messages and titles from Hangar Manager, Extended Room Titles and other Mods |
   | **`中文关键词搜索（需服务端检索更新）`** | Enables Chinese keyword input in the shop search box (requires the owner server update below) |
4. Click **`保存设置`** (Save settings) and restart the game.

- Any disabled switch shows the original text; real model codes (such as `FAZZ` and `GN-XIII`) and player-authored room titles or chat are never translated.
- If your server has not updated its search index yet, switch off **`中文关键词搜索（需服务端检索更新）`** so standard English search keeps working.

## Chinese search and filters

### For server owners: update the server search index

Chinese search requires updating two search procedures in SQL (no WorldServer restart needed):

1. In **SDGO Mod Manager**, open **`服主工具`** (Owner tools) -> **`商城商品`** (Shop).
2. Configure your workspace, WorldServer and client paths if not already bound.
3. Click **`更新中文检索`** (Update Chinese search).
   - This updates only the product-list and sale-option-list search procedures and Chinese aliases (backing up the originals first; if another tool modified either procedure, the update refuses cleanly).
   - It does not publish catalog drafts or change prices, wallets, inventories or deliveries.
   - Click **`更新中文检索`** again whenever you add or rename products.
4. When adding new products in Manager, product names and sale options must contain at least one Chinese character (model codes may remain).

### For players: search the shop

1. Open the in-game shop and choose a category, rank and payment type (**`All`** imposes no limit on that field).
2. Type part of a Chinese name (for example `高达` or `强袭`), an English name, or a model code into the search box (up to **36** Chinese or mixed characters; longer queries show a notice without being silently truncated).
3. Click the **magnifier** icon on the right (changing a dropdown alone does not run a query). Page navigation preserves your active search and filters.

## Logs

If expected translations do not appear, check your client files in Manager first:

1. Select your actual client under **`当前目录`** (Current Directory) in **SDGO Mod Manager**.
2. Open **`游戏功能`** -> **`商城中文汉化`** -> **`设置`** (or **`机体内容导入`** -> **`设置`**).
3. Under **`汉化数据检查`** (Localization data check), click **`检查汉化数据`** (Check localization data).
   - This is a read-only check (no database writes or receipt edits). The AI/bug-report copy buttons attach the same bounded summary without leaking source strings.
   - It distinguishes invalid dictionaries, disabled switches, and unresolved custom-content text ownership (showing the scope, `kind`, `id`, `offset`, and `capacity` of any broken custom field so the content author can fix and republish the package).
4. Restart the game after any fix and check `sdgo/logs/sdgo.log`:

| Log line | Meaning |
|---|---|
| `Chinese shop localization ready: <n> dictionary entries, <m> verified shop callers ...` | Shop localization loaded normally |
| `Chinese shop search bridge ready ...` | Chinese search bridge loaded normally |
| `shop search rejected overlong query ...` | Keyword exceeded 36 UTF-16 units and was not sent (keyword text is not logged) |
| `unit catalog display-text ownership index is invalid; kind=... id=... offset=... capacity=... reason=...` | Custom content text ownership error; run **`检查汉化数据`** and ask the package author to fix the source package |
| `localization caller is not verified: <name>` / `shop localization refused: ...` | Unsupported client executable; the Mod stayed disabled and original text is shown |

## Technical details

- **Panel-owner safety, Storage tabs & ownership guard:** Product-detail and hover hooks preserve the native panel owner (`ECX`) across translation, preventing a crash when opening shop details with custom product display records enabled; Storage (`CServiceCubbyholeBox`) General and Gift tabs are also localized (17 verified production callers total). Content-owned unit/weapon/skill records and matching text from `unit_catalog` bypass stock translation; unresolved ownership preserves original text.
- **Chinese search encoding (`~CN:`), filter bypass & query retention:** Native shop search converts input through code page 874 (corrupting Chinese characters), runs the chat profanity filter on the shop search box (`CUIEditBox+0x28C`), and clears the edit box after submit. At the verified shop keyword sites only, the Mod clears the shop search box's profanity-filter flag (chat boxes stay untouched), keeps the submitted keyword in the box across pages, and encodes Chinese or mixed queries as `~CN:` followed by UTF-16LE Base64 (at most `36` UTF-16 code units / `100` bytes). English/Thai queries and other UI screens keep native encoding. *(The shop search filter-bypass and query-retention improvements were inspired by community creator **孤独的厨二**, [Bilibili](https://space.bilibili.com/17327084), independently verified on `GOnline-54BE1568`.)*
- **Server search procedures & aliases:** The installed procedures decode `~CN:`, perform Unicode substring matching against published names and `@search:ProductID:Original` aliases, apply category, rank, subfilter and payment filters consistently across all categories (including global and hot), and share ordered results between the product list and sale-option list in one transaction.
- **Dictionary format (`zh-CN.ini`) & diagnostics:** `zh-CN.ini` is UTF-8 programme data (`Kind=name|description|option`, escapes `\n`, `\r`, `\t`, `\s`, `\\`, unique decoded `Source`). Custom names/descriptions belong in content packages and product names in the shop editor rather than local edits to `zh-CN.ini`. Field diagnostics such as `kind=2 id=9000001 offset=105 capacity=50` indicate an unterminated UTF-16 field (capacity `50` includes the NUL terminator, allowing at most `49` UTF-16 units).
- **Cross-Mod ABI & references:** Other Mods query unit, item and fixed UI text via `SdgoLocalizationLookupV1`. See [search and localization reference](investigations/shop-search-localization.md) and [unit-preview title notes](investigations/shop-preview-title-fix.md).
