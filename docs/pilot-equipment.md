# Reusable Pilot Equipment System

[简体中文](pilot-equipment.zh-CN.md) · [Back to the feature index](../README.md)

The reusable pilot equipment system (`pilot_equipment_client` + `pilot_equipment_server`) lets server owners configure named pilot entries backed by native skill IDs, grant them to players in **SDGO Mod Manager**, and allow players to freely equip or move those pilots across any owned units in the in-game **`机体详细`** (Unit detail) screen.

Inspired by [孤独的厨二](https://space.bilibili.com/17327084).

## Architecture & ownership

- **No hardcoded copyrighted pilot assets**: Pilot definitions, skill IDs, awakening `.wav` paths, and cut-in `.txr` paths live in your server database (`dbo.sdgo_mod_pilot_Catalog`) via the **`机师装备管理`** panel in Manager.
- **Persistent equipment across battles and dismantles**: Assigning a pilot writes its `NativeSkillId` to the native `tbl_UserUnits.SkillPartID` slot so every room participant automatically receives the skill. Server-side `AFTER UPDATE` and `AFTER DELETE` triggers protect the equipped slot from being cleared by normal match settlement while automatically detaching cleanly if the host unit is dismantled, gifted, or synthesized — without ever losing pilot ownership.
- **In-game UnitDetail panel**: Adds a top-left equipped pilot badge and top-right **`机师装备`** modal trigger on the unit detail 3D viewport to equip, switch, or unequip pilots cleanly via extension commands `0x1050..0x1052`.
- **Battle awakening feedback**: Hooks `skill_lifecycle_fix` to detect local 4th-skill activation transitions (`0 -> 1`), playing the pilot's configured digital voice and rendering a 2.35s animated D3D9 HUD cut-in banner at the end of 2D battle HUD rendering.
