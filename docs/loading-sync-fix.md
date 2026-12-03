# Multiplayer loading synchronization

[简体中文](loading-sync-fix.zh-CN.md) · [Back to the feature index](../README.md)

Prevents multiplayer battles from hanging on the loading screen when a slower player's readiness packet arrives late or when framework AI slots are scanned during loading timeouts.

| mod | host | part |
|---|---|---|
| `loading_sync_fix` | BattleServer | the whole feature |

## What it fixes

Two server bugs can stall a multiplayer match on the loading screen:

1. **Late player readiness:** When a slower player's earlier readiness confirmation arrives after faster players have already started or finished resource loading, the unpatched server reinitializes the loading phase and wipes the faster players' completion flags—and those clients never resend them, leaving the room stuck forever. With this fix, the loading phase initializes only once while late players still get their normal start notification. This helps rooms both with and without AI.
2. **AI slots counted in timeouts:** The server tracks human counts to finish loading, yet its timeout scans also check AI slots (which never send human loading acknowledgements) and pass them to player removal, corrupting the human count. With this fix, framework AI slots are skipped during loading scans and timeouts.

## Installation and status

This fix installs automatically with the server framework package on every BattleServer that hosts these rooms and takes effect after restarting the affected channels. No client files, room commands, or user settings are required. In SDGO Mod Manager it appears under **`内置修复`** (Built-in Fixes) as **`多人加载同步修复`** with **`自动生效`** (Automatic).

For troubleshooting, click **`开发者选项`** (Developer Options) to temporarily toggle it off and restart the affected BattleServer channels.

## Logs and troubleshooting

Check `sdgo\logs\sdgo.log` on every BattleServer channel to verify `loading_sync_fix` loaded. Every channel accepting these rooms must have the fix installed; updating only some channels leads to intermittent hangs. Network disconnections, missing client resources, and client work-queue failures can also stall loading and require separate diagnosis.

## Technical details

The supported native host is `BattleServer-548A891D-0046C000`; mismatched signatures refuse to load. The loading phase initializes once so late readiness preserves existing completion flags, phase state, and deadlines. Framework AI slots following the framework AI identity convention in PvP and mission rooms are excluded from the initial loading scan, progress retries, timeout selection, resource loading, and final start confirmation. If a human host leaves, the replacement scan picks another human; on-time human acknowledgements, native retries, and removal of genuinely timed-out humans use the original code paths without modifying the server executable or player data.
