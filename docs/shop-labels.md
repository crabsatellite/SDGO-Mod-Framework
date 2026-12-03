# Shop rental and Unicode labels

[简体中文](shop-labels.zh-CN.md) · [Back to the feature index](../README.md)

Makes shop sale options readable in `GOnline-54BE1568-00C97000` by replacing question-mark Thai text with clear labels such as "7-day rental" and "permanent", numeric item quantities, and optional Chinese names from the shop catalog.

| mod | host | part |
|---|---|---|
| `shop_labels` | client | the whole feature |

## What it does

In the unpatched client, shop sale options (such as the Thai `7วัน`) are decoded through code page 874 and turn into question marks. With `shop_labels` active, hover details, the purchase window, and the gift window show readable rental/permanent tags and numeric counts, and can display custom Chinese option names exported by the server's shop catalog. Prices, currencies, durations, and purchase handling are unchanged.

This is not a global font or chat fix, and it cannot recover product names already stored as question marks in the database. The activity capsule currency label is handled by the separate [capsule currency fix](https://github.com/crabsatellite/SDGO-Mod-Framework/blob/master/docs/capsule-currency-fix.md).

## Installation and settings

Installed automatically with the client framework (or via the server owner's client package or update). Unlike automatic fixes in **`内置修复`** (Built-in Fixes), this Mod appears directly under **`游戏功能`** (Game features) in SDGO Mod Manager because it has user-configurable settings.

Open **`游戏功能`** -> **`商城物品显示`** -> **`设置`** (Settings), adjust the options below, click **`保存设置`** (Save settings), and restart the client:

| Manager label | key | default | meaning |
|---|---|---|---|
| **`显示永久物品标签`** | `ShowPermanent` | `1` | mark permanent items as permanent |
| **`显示租赁物品标签`** | `ShowRental` | `1` | show the actual rental duration |
| **`使用自定义中文名称`** | `UseUnicodeOverrides` | `1` | read custom option names from `display.ini` |

When server-owner tools are visible, the detail view also provides **`打开服主管理`** (Open owner management) to jump straight to **`商城商品`** (Shop catalog).

### Custom option names (`display.ini`)

`sdgo\mods\shop_labels\display.ini` is a UTF-16LE file (also exported by the [shop catalog](shop-catalog.md)). When `ShowRental` or `ShowPermanent` applies to an option, that tag is shown; otherwise, a matching entry in `display.ini` supplies the custom Chinese name—only while all numeric business fields (`Category`, `Validity`, `Payment`, `Price`) still match the live option:

```ini
; Save as UTF-16LE
[option:3806]
Category=1110549
Validity=7
Payment=2
Price=9900
Text=租赁 7 天
```

## Logs and troubleshooting

When active, `sdgo\logs\sdgo.log` records:

```text
shop_labels: rental/permanent labels enabled; <n> Unicode option overrides; prices and currency untouched
```

An invalid `display.ini` logs `invalid shop display configuration`. Stale overrides whose ID or numeric fields no longer match are ignored automatically.

## Technical details

The client converts sale-option names with code page 874 (Thai). The mod hooks `shop.buy_options.populate`, `shop.gift_options.populate`, and `shop.tooltip.option` to track which option rows are being populated, and `text.ansi_to_wide` to replace CP874 conversion only for those rows (passing all other text conversions to the original function). The rental flag comes from option category metadata (`GridData` type `0x22`, byte `+0x6D` via `shop_labels.grid_data` / `shop_labels.grid_find`; callers must use a single-byte return type because `AL` can leave pointer residue in upper `EAX` bits). Count-based offers recover numeric quantities from metadata; hover tables use compact labels while buy/gift dropdowns keep full labels and native formatted prices.

For standalone patching with `SDGO-ShopLabels-Patch`, close the target game and run:

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File .\Install.ps1 -Target "D:\Games\SDGO"
```

Optional flags: `-ConfigFile "D:\Share\runtime-display.ini"` imports `display.ini` during install; `-Uninstall` removes the mod (backing up configuration to `sdgo\shop-backups\`) while preserving shared framework files.
