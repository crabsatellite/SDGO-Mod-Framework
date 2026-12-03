# First login lobby music

[简体中文](lobby-music-fix.zh-CN.md) · [Back to the feature index](../README.md)

Restores the first-login lobby music track before the first battle of each login session.

| mod | host | part |
|---|---|---|
| `lobby_music_fix` | client | the whole feature |

## What it fixes

When logging into the game, the lobby normally plays a dedicated first-login track before your first battle, then switches to the standard lobby track after you return from combat. In the unpatched client, the standard track plays immediately on login.

With this fix active, native lobby requests for `BGM/0042.mp3` play `BGM/0043.mp3` until you actually enter your first battle of that login session. After entering a battle, returning to the room and later lobby screens use `0042`; returning to the login screen starts a fresh session (cancelling a loading screen before a battle actually starts does not count). The game's own music switch, volume, battle music, result music, and custom music remain unchanged.

## Installation and status

This fix installs automatically with the client framework (or via the server owner's client package or update) and takes effect after restarting the client; no server installation or room command is needed. In SDGO Mod Manager it appears under **`内置修复`** (Built-in Fixes) as **`首次登录大厅音乐修复`** with **`自动生效`** (Automatic) and no user settings.

Supports `GOnline-54BE1568-00C97000`; mismatched signatures refuse to load. For troubleshooting, click **`开发者选项`** (Developer Options) to temporarily toggle it off and restart the client.

## Logs and troubleshooting

Check `sdgo\logs\sdgo.log` to confirm `lobby_music_fix` loaded. Both tracks must already exist in the client package (the public Mod ships no music files); if `BGM/0043.mp3` is missing, the Mod falls back to `0042` and logs a warning. `stream_open=1` and a Miles playing status confirm the original player opened the stream, so if no sound is heard, check the in-game music switch, volume, and system audio output.

## Technical details

The fix tracks state per login session independently of an account's historical battle count. It passes the selected track path to the original Miles player while preserving its looping, fade, and output settings, and never forces playback when in-game music is disabled.
