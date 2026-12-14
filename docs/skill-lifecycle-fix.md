# HP-gated passive skill lifecycle fix

[简体中文](skill-lifecycle-fix.zh-CN.md) · [Back to the feature index](../README.md#core-fixes)

Fixes HP-threshold passive skills staying active after respawn or healing above their HP threshold, and ensures dead (zero-HP) units cleanly deactivate active passives instead of retaining or activating them.

| Mod | Host | Part |
| --- | --- | --- |
| `skill_lifecycle_fix` | Client | Automatic fix |

## What it fixes

In shipped `GOnline-54BE1568`, `CSkill::CheckCondition` has two defects:

1. **Unconditional active fast-exit:** Whenever `skill->active == 1`, `CheckCondition` returns immediately before evaluating the HP-threshold deactivation branches, leaving HP-gated passives (condition types `1` and `2`) active even after a unit respawns at full HP or is healed above its threshold.
2. **`awakeMode`-only zero-HP cleanup:** Deactivating an active skill when `unit->hp <= 0` was gated on `unit->awakeMode == 1`, skipping normal units on death and allowing zero-HP evaluations to trigger HP-threshold passives.

This fix evaluates zero-HP cleanup for all units and deactivates active HP-threshold passives (`condType` 1 or 2) whenever `(hp * 100) / maxHp > threshold`, forwarding all other skills and states unchanged.

## Installation and status

Installs automatically with SDGO Mod Framework 1.16.97 or the server owner's client update and appears under **`内置修复`** (Built-in Fixes) as **`血量被动技能生命周期修复`** with no player settings.

## Acknowledgements

The identification of HP-gated passive respawn persistence and zero-HP cleanup gaps was informed by community creator **孤独的厨二** ([Bilibili](https://space.bilibili.com/17327084)), independently verified and implemented natively for `GOnline-54BE1568`.
