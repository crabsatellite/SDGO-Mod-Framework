# Mission cutscene control and player-list fix

[简体中文](mission-cutscene-fix.zh-CN.md) · [Back to the feature index](../README.md#core-fixes)

Fixes local player controls remaining locked after natural stage 2–8 mission cutscenes complete, and guards mission stage object hiding/restoring against duplicate player-list entries or null hidden-object pushes.

| Mod | Host | Part |
| --- | --- | --- |
| `mission_cutscene_fix` | Client | Automatic fix |

## What it fixes

1. **Natural cutscene control lock:** In shipped `GOnline-54BE1568`, pressing `Esc` to skip a mission phase cutscene unlocks `CLocalPlayer` (`+0x2B65 = 0` and `+0x31E9 = 1`), whereas letting the cutscene finish naturally through `CMissionMode::DemoEnd` clears the demo flag without unlocking player movement and firing. When `CMissionMode::DemoEnd` transitions the active demo flag from `1` to `0` for a non-observer player, this fix invokes the same native unlock helpers.
2. **Duplicate player-list double-free guard:** `CGameDocument::AddPlayer` unconditionally appends to `m_lsPlayer` (`doc+0x48`), while `CGameDocument::Clear` deletes every list entry on battle exit. This fix checks whether the object is already present in `m_lsPlayer` before appending.
3. **Null `phase_hide` guard:** `map.phase_hide` skips pushing an entry when `FindObject(id)` returns null, preventing a null-pointer dereference on subsequent phase transitions.

## Installation and status

Installs automatically with SDGO Mod Framework 1.16.97 or the server owner's client update and appears under **`内置修复`** (Built-in Fixes) as **`任务过场失控与玩家列表保护`** with no player settings.

## Acknowledgements

The diagnosis of natural mission cutscene control lock and player-list duplicate crashes was informed by findings shared by community creator **孤独的厨二** ([Bilibili](https://space.bilibili.com/17327084)), independently audited and implemented natively for `GOnline-54BE1568`.
