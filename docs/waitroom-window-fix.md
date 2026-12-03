# Wait-room window initialization guard

[简体中文](waitroom-window-fix.zh-CN.md) · [Back to the feature index](../README.md)

Fixes the client sometimes closing right after a waiting room is created.

| mod | host | part |
|---|---|---|
| `waitroom_window_fix` | client | the whole feature |

## What it fixes

Right after a room is created, Windows can query the waiting-room window's icon before the game has finished attaching the room view. Because the unpatched client attempts to read that unattached view, the game can close unexpectedly right after room creation.

With this fix active, icon queries arriving before the view is ready are handed off safely to Windows' default window handling, while normal room entry and subsequent window messages proceed unchanged.

## Installation and status

This fix installs automatically with the client framework (or via the server owner's client package or update) and takes effect after restarting the client; no server configuration is needed. In SDGO Mod Manager it appears under **`修复归档`** (Fix archive) as **`房间窗口初始化保护`** with **`自动生效`** (Automatic) and no user settings.

The Mod activates only on the supported original client; a different build is left unhooked and logged. For troubleshooting, click **`显示开发信息`** (Show developer info) to temporarily toggle it off and restart the client.

## Logs and troubleshooting

Check `sdgo\logs\sdgo.log` if room entry still fails: an unmatched client signature logs why the hook was skipped. Include the client log and room-entry steps when reporting a failure.

## Technical details

While the native waiting-room service is still attaching its view, Windows may send `WM_GETICON` to the window callback, which otherwise dereferences a null view pointer. When `WM_GETICON` arrives with an absent view, the Mod returns the callback's usual unhandled result so the application's default window path answers the query. Once the view is attached, the original callback receives its original arguments; all other messages follow the original path. The hook requires the supported native client profile and complete original callback fingerprint.
