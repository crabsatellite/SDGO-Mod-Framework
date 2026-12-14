# Wait-room host M-key quick random map

[简体中文](waitroom-random-map.zh-CN.md) · [Back to the feature index](../README.md#gameplay-extensions)

Lets a PvP waiting-room host press **`M`** to switch directly to another random playable map for the current room mode without opening the map selection dialog.

| Mod | Host | Purpose |
| --- | --- | --- |
| `waitroom_random_map` | Client | Listen for host `M` key in PvP wait rooms and send native `0x087C` map selection |

## How to use

1. Enable **`等候室房主按 M 键随机换图`** (`waitroom_random_map`) in **SDGO Mod Manager** under **`游戏功能`** (Game features) and restart the game.
2. Create or host a normal PvP room (Normal, Death Match, Grid, Tag, or Leader).
3. When no text box (chat, room title, or password) has input focus, press **`M`** to switch to a random playable map from the client's native `CMapTable` for the current mode. The current map is automatically excluded whenever more than one map is available.

- Non-host players, mission rooms, modifier combinations (`Ctrl+M` / `Alt+M` / `Shift+M`), key auto-repeat, and focused chat/input boxes are ignored.
- A 250 ms debounce prevents accidental bursts when tapping `M`.

## Technical details

- **Supported host:** `GOnline-54BE1568-00C97000`.
- **Hook order:** Hooks `window.waitroom_message` at `order=125` (strictly after `waitroom_window_fix` at `order=13`).
- **Native packet:** Sends the stock 17-byte `0x087C` fixed-map selection packet (`select_mode=0`) using rejection-sampled `BCryptGenRandom` over valid map IDs (`1..255`).
- **Acknowledgements:** Quick host `M`-key map switching was inspired by community creator **孤独的厨二** ([Bilibili](https://space.bilibili.com/17327084)) and the community LSS room map-switch concept, independently reimplemented natively for `GOnline-54BE1568`.
