# Agent room-view error forwarding fix

[简体中文](agent-room-view-error-fix.zh-CN.md) · [Back to the feature index](../README.md)

Fixes occasional unrelated error dialogs appearing during room actions.

| mod | host | part |
|---|---|---|
| `agent_room_view_error_fix` | AgentServer | the whole feature |

## What it fixes

During room operations, the unpatched AgentServer sometimes forwards a truncated error message from BattleServer to the client, causing the client to read uninitialized data and show an error pop-up unrelated to what actually happened.

With this fix active, the full room-view error reply is forwarded cleanly. Whenever a room action genuinely fails, the client still receives and displays the original native error.

## Installation and status

Install the server framework package on every AgentServer serving players and restart those AgentServer processes; clients need no matching component. In SDGO Mod Manager it appears under **`内置修复`** (Built-in Fixes) as **`房间视图错误转发修复`** with **`自动生效`** (Automatic) and no user settings.

For troubleshooting, click **`开发者选项`** (Developer Options) to temporarily toggle it off and restart AgentServer.

## Logs and troubleshooting

Check `sdgo\logs\sdgo.log` on each AgentServer to confirm `agent_room_view_error_fix` loaded. Every AgentServer forwarding player traffic needs the fix installed.

## Technical details

The original AgentServer routes the native room-view error reply `0x0880` to the authenticated client, but forwards only the first four bytes of BattleServer's eight-byte reply, leaving the client to read unrelated memory for the missing error field. The Mod preserves the full eight-byte reply at that verified Agent forwarding call while keeping the destination player, native error code, send flags, room logic, and all other packets unchanged.
