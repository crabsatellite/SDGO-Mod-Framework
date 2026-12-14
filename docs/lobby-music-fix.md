# Lobby, battle, and result music picker

[简体中文](lobby-music-fix.zh-CN.md) · [Back to the feature index](../README.md)

Restores the first-login lobby music track (`BGM/0043.mp3`) and optionally overrides lobby, battle, or result background music with any local `.mp3` file under `BGM\` or `random` pool playback.

| mod | host | part |
|---|---|---|
| `lobby_music_fix` | client | the whole feature |

## What it does

- **First-login intro preservation (`FirstLoginIntro=1`):** Before your first battle of each login session, requests for `BGM/0042.mp3` play `BGM/0043.mp3` when present on disk. After entering a battle (`app_state == 22`), returning to rooms and lobbies plays `0042.mp3`; returning to the login gate starts a fresh session.
- **Custom Lobby / Battle / Result BGM:** In **SDGO Mod Manager** -> **`内置修复`** -> **`大厅、战斗与结算背景音乐`** -> **`设置`**, set:
  - `LobbyBgm`: leave blank for default (`0043`/`0042`), enter a filename such as `my_lobby.mp3` (resolved under `BGM\`), or `random`.
  - `BattleBgm`: leave blank for map default, enter a specific `filename.mp3`, or `random` (automatically excludes lobby/result tracks `0042.mp3`, `0043.mp3`, `0017.mp3` when other `.mp3` files exist and avoids immediate back-to-back repeats).
  - `ResultBgm`: leave blank for native `0017.mp3`, enter a specific `filename.mp3`, or `random`.
- **Safety & fidelity:** Invalid filenames, non-`.mp3` extensions, directory traversal (`..`, slashes, drive prefixes), and missing files are refused loudly with a warning in `sdgo.log`, falling back safely to the native request. Original game music switches, volume levels, and fades remain untouched.

## Attribution

Custom Lobby/Battle/Result BGM picker UX inspired by Bilibili creator **[孤独的厨二](https://space.bilibili.com/17327084)** and reimplemented cleanly in C++ for `SDGO-Mod-Framework`.
