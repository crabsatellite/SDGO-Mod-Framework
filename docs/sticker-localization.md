# Chinese stock sticker names

[简体中文](sticker-localization.zh-CN.md) · [Back to the feature index](../README.md)

`sticker_localization` displays reviewed stock sticker names and stock shop sticker categories in Simplified Chinese, while leaving sticker artwork, sizes, inventory counts, prices and custom stickers untouched.

| Item | Details |
|---|---|
| Who configures it | Players (or owners when preparing a client package) |
| Where | Client (`sticker_localization`) |
| Requires | **`原生界面中文汉化`** (`ui_localization`) enabled; shop categories also use **`商城中文汉化`** (`shop_localization`) |

## How to use

1. Players receive `sticker_localization` through the server owner's client package or update.
2. Open **SDGO Mod Manager**, select your client under **`当前目录`** (Current Directory), and open **`游戏功能`** (Game features).
3. Make sure both **`原生界面中文汉化`** (Chinese native interface text) and **`原版贴纸名称中文汉化`** (Chinese stock sticker names) are enabled. (To translate sticker categories in the shop as well, keep **`商城中文汉化`** enabled.)
4. To toggle the sticker option specifically, click **`设置`** (Settings) on **`原版贴纸名称中文汉化`**, switch **`汉化原版贴纸名称`** (Translate stock sticker names, enabled by default), click **`保存设置`** (Save settings), and restart the game.

## Examples: translated vs. preserved names

Only exact matches against the reviewed stock baseline are translated. Custom stickers, ambiguous transliterations, incomplete stock strings and altered text keep their exact original wording.

**In-game sticker names:**

| Sticker ID | Original text | In-game display | Why |
| ---: | --- | --- | --- |
| `240005` | `Triangle Sticker` | `三角形贴纸` | Exact reviewed stock English name |
| `240358` | `삼국전 여포군 스티커` | `三国传吕布军贴纸` | Reviewed stock Korean sticker name |
| `240009` | `즐 Sticker` | `즐 Sticker` *(retained)* | Ambiguous proper-name transliteration |
| `240335` | ` Sticker` | ` Sticker` *(retained)* | Incomplete stock source string |
| Custom sticker | Any custom name | *(retained)* | Owned by loaded sticker catalog |

**Shop sticker categories (when **`商城中文汉化`** is also enabled):**

| Category ID | Original category | Shop display | Notes |
| ---: | --- | --- | --- |
| `1710001` | `삼각형 스티커` | `三角形贴纸` | Reviewed category target |
| `1710005` | `즐 스티커` | `“兹尔”贴纸（音译）` | Category target is independent from the native sticker string |
| `1720156` | `龍 Sticker` | `龍贴纸` | Category target applies to the shop entry only |

## Technical details

- **Single-hook delegation:** `sticker_localization` installs no second hook on the native `GridData` lookup site. Instead, `ui_localization`'s existing `GridData` hook delegates sticker lookups to `SdgoStickerLocalizationLookupV1`, and `shop_localization` delegates family-17 sticker categories to `SdgoStickerShopLocalizationLookupV1` (custom shop product titles still take priority).
- **Row layout & safe copy:** When a sticker matches, `ui_localization` copies the full `409`-byte native sticker row, replaces only the `50`-wide-character name slot at bytes `5` through `104`, and returns a stable cached row copy without modifying original resource archives or adjacent fields.
- **Exact coverage & ownership guard:** The stock dictionary covers `298` exact `(sticker_id, source)` keys from the `414`-row baseline (`286` reviewed ASCII-English rows plus `12` unambiguous non-ASCII rows) and `347` family-17 shop category projections. Before returning any translation, both lookups check `sticker_catalog` ownership (`SDGO_STICKER_CATALOG_NOT_OWNED`); if a sticker is owned by custom content or ownership cannot be confirmed, the original text is always preserved.
