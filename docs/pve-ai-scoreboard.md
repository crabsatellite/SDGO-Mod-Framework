# PvE AI TAB roster

[简体中文](pve-ai-scoreboard.zh-CN.md) · [Back to the feature index](../README.md)

The PvE AI TAB roster is a client-side automatic fix. Whenever a mission has registered allied AI teammates—such as [co-op mission wingmen](coop-wingmen.md)—holding `TAB` displays those AI teammates alongside human players in the game's native battle roster.

![AI teammate names, HP bars and scores in the native TAB roster](pve-ai-scoreboard-demo.webp)

## What it does

- **Visible teammate stats:** Each AI row shows the pilot's name, HP bar, unit, kills, assists, and score in the shipped `TAB` panel.
- **Persists while respawning:** If an AI teammate is destroyed or waiting to respawn, its row remains visible on the roster because its match record still exists.
- **No manual setup:** It has no configuration fields and needs no room-title commands.

## How to enable and check it

1. Install the client programme package (delivered via the server owner's client package or update) and restart the game.
2. In SDGO Mod Manager, open **`内置修复`** (Built-in Fixes) and confirm **`PvE AI 队友 TAB 列表修复`** (PvE AI teammate TAB roster fix) shows **`自动生效`** (Active automatically).

## Compatibility and troubleshooting

- **Works across maps and AI sources:** This fix is not tied to any specific imported map and does not strictly require `mission_ai`; it displays any AI teammate that a mission system has properly registered in a teammate slot.
- **Normal missions & PvP:** PvP rooms and missions without registered AI keep their original behavior.
- **AI not appearing on `TAB`:** Verify that the client has been restarted after installation, that **`PvE AI 队友 TAB 列表修复`** is active under **`内置修复`** (Built-in Fixes), and that the mission actually registered allied AI participants (for example via `!ai` with `coop_ai` + `mission_ai`).

## Technical details

- **Display-order hook:** The Mod only extends the native roster's temporary display order while the `TAB` panel is actively drawing, then immediately restores the original order and row state afterward.
- **Identity verification:** When a newly spawned live AI unit is present, it is checked against the room's roster record before its row is populated; invalid or conflicting slots are skipped without altering gameplay state.
- **Gameplay isolation:** Mission player count (`GetNumPlayer()`), unit records, HP, lives, positions, respawn rules, enemy targeting, and mission scripts are never modified. The fix uses the shipped `TAB` panel with no custom UI.
