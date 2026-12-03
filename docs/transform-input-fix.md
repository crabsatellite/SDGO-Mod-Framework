# Missing-animation transformation input recovery

[简体中文](transform-input-fix.zh-CN.md) · [Back to the feature index](../README.md)

Fixes Apsalus III and verified imported unit chains getting stuck after transforming when a transition animation is missing, preventing movement and attacks from locking up.

| mod | host | part |
|---|---|---|
| `transform_input_fix` | client | the whole feature |

## What it fixes

When Apsalus III (`24787/24788`) or an imported multi-form unit chain transforms to or from a form whose transition animation (`change_ma` or `change_ms`) is missing, the unpatched client waits indefinitely for animation completion and leaves the unit unable to move or attack.

With this fix active, those transitions complete through the game's normal wait and transformation-release path so movement and attacks recover immediately. Normal transformations, inventory, levels, upgrades, and paint remain untouched.

## Installation and status

This fix installs automatically with the client framework (or via the server owner's client package or update) and takes effect after restarting the client. In SDGO Mod Manager it appears under **`修复归档`** (Fix archive) as **`缺失动画的变形卡死修复`** with **`自动生效`** (Automatic) and no user settings.

Supports `GOnline-54BE1568-00C97000`. For troubleshooting, click **`显示开发信息`** (Show developer info) to temporarily toggle it off and restart the client.

## Logs and troubleshooting

Check `sdgo\logs\sdgo.log`:

- `missing-animation transform input recovery active`: confirms the fix loaded.
- `null transform animation: queued native WAIT and TransformRelease`: records that a missing-animation transition was recovered.

If a lockup still occurs, include the starting form, transformation direction, battle mode, and client version in a bug report. Regression testing is covered in [native GameTest](game-test.md).

## Technical details

### Native behavior

An alternate-form sortie can swap models before requesting a missing `change_ma` animation (and the reverse edge can request a missing `change_ms`), returning a zero animation handle while prior animation events remain active.

The Mod invokes the original update once and intervenes only when transformation mode is `3`, the requested animation handle is zero, prior animation events remain, and a valid target is latched—covering the `24787/24788` pair and, via the read-only `SdgoIsImportedTransformRecoveryV1` query from `unit_catalog`, owned living imported chains whose controller target matches an already committed graph edge. It queues the native empty-event `WAIT` path and `TransformRelease` without adding animations, forcing timeouts, resending requests, or bypassing server graph authority.

Pinned native functions (`GOnline-54BE1568-00C97000`): `TransformUpdate` (`0x006D9AD0`), `TransformRelease` (`0x006D8E40`), `CUnit::Transform` (`0x006798F0`), state signal (`0x00BE3920`), movement FSM (`CUnit+0x9C8`), and transform-request owner (`+0x21C`).
