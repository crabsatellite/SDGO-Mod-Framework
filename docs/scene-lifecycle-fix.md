# Scene registration lifecycle fix

[简体中文](scene-lifecycle-fix.zh-CN.md) · [Back to the feature index](../README.md)

Fixes an occasional crash during scene cleanup after a scene object moves to another area.

| mod | host | part |
|---|---|---|
| `scene_lifecycle_fix` | client | the whole feature |

## What it fixes

When a scene object moves from one spatial area to another, the unpatched client removes it from the old area first and only then tries to allocate a list entry for the new area. If that allocation fails, the object can end up half-moved—still pointing to an old owner that no longer tracks it—causing a crash later during cleanup.

With this fix active, the new list entry is allocated before detaching the old one, so failed allocations leave the existing scene registration valid and normal movement behaves identically to the original game.

## Installation and status

This fix installs automatically with the client framework (or via the server owner's client package or update) and takes effect after restarting the client; no server configuration is needed. In SDGO Mod Manager it appears under **`内置修复`** (Built-in Fixes) as **`场景登记生命周期修复`** with **`自动生效`** (Automatic) and no user settings.

The Mod activates only on the declared original client build after verifying the host profile, required native symbols, and full function fingerprint. For troubleshooting, click **`开发者选项`** (Developer Options) to temporarily toggle it off and restart the client.

## Logs and troubleshooting

If `sdgo\logs\sdgo.log` reports a missing symbol or fingerprint mismatch, verify you are running the supported client from the server owner; include the client log when reporting a failure on that build.

## Technical details

The Mod allocates the destination's detached native list node first via the original allocator. Only after allocation succeeds does it remove the old registration, append the prepared node, and assign the new owner. Normal movement preserves the original list shape and ownership, and keeps these native behaviors:

- Moving to the current owner remains a no-op.
- Native list-allocator, removal, and owner-setter routines remain in use.
- Native allocation exceptions propagate unchanged, and null allocations leave the old registration and owner intact.
- Native list-capacity errors retain their original message and exception path.

`SdgoSceneLifecycleGetStatusV1` exposes read-only counters for reparent calls, allocation attempts, committed transfers, same-owner calls, initially unowned scenes, null allocations, and capacity errors without mutating state.
