# Chinese shop art labels

[简体中文](shop-art-localization.zh-CN.md) · [Back to the feature index](../README.md)

Translates rank text baked directly into supported shop artwork that cannot be handled by normal shop text localization.

| mod | host | part |
|---|---|---|
| `shop_art_localization` | client | overlays verified paint artwork with Chinese rank text |

## What it does

Some shop items bake Thai rank text directly into their image asset rather than storing it as text. `shop_art_localization` currently covers the verified grey paint can: the original can, chevron, and black label strip remain intact while the Thai rank text is covered and the native shop row displays **上士及以上** ("Staff Sergeant or above").

Prices, currencies, purchase requirements, product records, and server checks are unchanged; unknown artwork is left untouched. Ordinary item names and descriptions are handled separately by [Chinese shop localization](shop-localization.md).

## Installation and controls

Install through the server owner's client package or update (or Mod Manager). Unlike automatic fixes in **`内置修复`** (Built-in Fixes), this Mod appears directly under **`游戏功能`** (Game features) as **`商城图片文字汉化`** with a simple ON/OFF toggle (enabled by default) and no extra parameters.

Toggle it on or off in **`游戏功能`** and restart the client for the change to take effect.

## Logs and troubleshooting

If the Chinese label does not appear, confirm **`商城图片文字汉化`** is enabled under **`游戏功能`**, restart the client, and verify the item still uses the supported grey paint-can artwork. A client build with a different native signature disables the Mod instead of applying an unverified overlay.

## Technical details

The exact artwork match is `sprs/17825.spr`. The overlay attaches input-disabled native children (`ModShopArtBackground{row}` and `ModShopArtText{row}` for rows `0` through `7`) owned by the original shop dialog and tied to the visibility of each `Goods3DRender` row, so paging, category switching, searches, empty rows, and reopening the shop follow the native lifecycle. `ModShopArtText{row}` displays `上士及以上` only when the matching verified artwork row is visible; no replacement `.spr`, `.txr`, or other game assets are distributed.
