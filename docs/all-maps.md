# Complete PvP All Map

[简体中文](all-maps.zh-CN.md) · [Back to the feature index](../README.md#gameplay-extensions)

Expand a PvP room's **All Map / Random Map** option to draw from the complete PvP map pool instead of the smaller default rotation. Mission-only maps remain restricted to mission modes.

| Mod | Install on | Purpose |
| --- | --- | --- |
| `all_maps` | Every serving BattleServer | Draw and announce the match map from the full PvP pool |

Only the server owner configures this feature. Players need no client Mod; rooms receive the chosen map through the game's normal start and announcement flow.

## Setup in SDGO Mod Manager

1. Stop every BattleServer instance you plan to update.
2. Open **SDGO Mod Manager**, select each serving BattleServer, and enable **`完整对战随机地图池 · 对战服务端`** (Complete PvP random map pool · Battle Server, `all_maps`).
3. Save the settings and restart all enabled BattleServer instances.
4. In game, create a PvP room and choose **All Map / Random Map** in the map selector.

This Mod has no extra settings. Disabling it in Manager and restarting that BattleServer restores the native random-map pool.

## Pool rules

The Mod builds the shared PvP pool from the map catalog loaded by the server. A map is included once if it is marked for at least one standard PvP mode:

- Normal
- Death Match
- Grid
- Tag
- Leader

All supported PvP room modes share this pool while keeping their own battle rules unchanged. Other map choices keep their native behavior:

- Specific fixed maps
- Hot Map
- Fast Map
- Custom random sets
- Mission and special AI modes

Mission-only, training-only, and archive-only terrain resources are never added to the PvP pool.

## Troubleshooting

| Symptom | What to check |
| --- | --- |
| **All Map** still uses the small default pool | Confirm **`完整对战随机地图池 · 对战服务端`** (`all_maps`) is enabled on the serving BattleServer and that the server was restarted |
| Different rooms behave differently | Confirm `all_maps` is enabled on **every** BattleServer instance serving PvP channels |
| Room start is rejected | Check the BattleServer log for a catalog or random-source error; the Mod rejects the draw rather than falling back to an invalid map |
| Fixed, Hot, Fast, or custom random maps did not change | By design, those map modes continue to use native selection rules |

## Technical details

- **Supported host:** `BattleServer-548A891D-0046C000`. Unmatched executables or unverified required symbols leave the Mod disabled.
- **Catalog & randomness:** Reads the server's native linked `MapFile` table and selects unbiasedly using rejection-sampled system randomness without rewriting catalog flags or map files. Catalog row zero is the native random-map marker and is never treated as a playable map; if the catalog or random source errors, the Mod refuses the draw rather than returning row zero.
- **Log marker:** Writes `All Map mode=` to the server log when performing an authoritative draw.
- **Focused policy test:**

```powershell
ctest --test-dir build/native -C Release -R all_maps_offline --output-on-failure
```
