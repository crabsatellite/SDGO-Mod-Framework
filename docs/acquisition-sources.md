# Unit acquisition sources

[简体中文](acquisition-sources.zh-CN.md) · [Back to the feature index](../README.md)

`acquisition_sources` summarizes where each unit and blueprint can currently be obtained right inside the game's native **`机体一览`** (Unit encyclopedia) acquisition box, combining quest rewards, live capsule machines, shop offers, blueprint synthesis and adjutant drops.

The game’s built-in quest reward section shows the quest title and rank. Manager also shows the objective for active quests that directly reward a unit. For paired PvP quests, open **任务 → 对战** and select the named quest. The game and Manager follow the quest item to its unit, including records installed through custom unit packages. This is a source hint, independent of delivery through [Storage → Gifts](quest-gifts.md). Keep client and server definitions in sync. Personal eligibility and completion are shown on the quest page.

![Unit encyclopedia: hover to read shop and adjutant blueprint sources](acquisition-sources-demo.webp)

| Item | Details |
|---|---|
| Who configures it | **Players** enable the client toggle (or receive it enabled in the owner's package); lines reflect the owner's **applied/published** server & client configurations |
| Where | Client (`acquisition_sources`) |
| Effect | Appends live capsule, shop, synthesis and operator blueprint sources to native unit encyclopedia descriptions |

## How to use

1. Players receive `acquisition_sources` through the server owner's client package or update.
2. Open **SDGO Mod Manager**, select your client under **`当前目录`** (Current Directory), go to **`游戏功能`** (Game features), make sure **`机体获得方式`** (Unit acquisition sources) is switched on, and restart the game if changed.
3. In game, open **`机体一览`** (Unit encyclopedia) and select any unit. Hover over the acquisition text to read the full tooltip when the list spans multiple lines.

## What sources appear

Only **already-applied / published** owner configurations appear (saving an unpublished draft in Manager does not change what players see):

| Source type | Example lines shown on **`机体一览`** | What drives it |
|---|---|---|
| **Capsule machines** | Activity / custom capsule machine numbers as displayed in game | Published capsule catalog |
| **Shop offers** | Visible unit or blueprint store offers (distinguishing purchases from rentals) | Published shop catalog |
| **Blueprint synthesis** | `设计图合成：…` | Synthesis recipes for the unit |
| **Blueprint drops & sources** | `设计图《…》获得：…` (shop blueprint items, enabled operator blueprint drops) | Published shop & enabled operator drop rules |

- Every provider integration is optional: if a feature is disabled or absent, the encyclopedia keeps working normally and omits only that provider's lines.
- [Chinese native interface text](ui-localization.md) can be toggled independently; custom unit descriptions continue to come from their custom content packages.

## Technical details

- **Provider interface (`SdgoAcquisitionSourcesV1`):** Loaded provider modules export `SdgoAcquisitionSourcesV1` and synchronously append rows (capped at `128` rows and `16,384` UTF-16 code units per batch). The consumer checks version, bounds and completion status, discarding any incomplete batch as a whole.
- **Native control injection:** Contributions are appended after the native short-buffer conversion completes and written directly into the encyclopedia's existing `CStatic` text control (total displayed buffer capped at `16,384` wide characters). Original resource archives, unit records, prices and drop rules remain unchanged.
