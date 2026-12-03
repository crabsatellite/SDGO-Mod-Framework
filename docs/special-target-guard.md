# Special-target selection guard

[简体中文](special-target-guard.zh-CN.md) · [Back to the feature index](../README.md)

Prevents out-of-bounds memory reads when the client's randomized special-attack target picker encounters a corrupted target count.

| mod | host | part |
|---|---|---|
| `special_target_guard` | client | the whole feature |

## What it fixes

When a special attack picks a random target, the game reads from a list that holds at most 12 targets. If memory corruption leaves that count negative or above 12, the unpatched client tries to index outside the list and can crash.

With this fix active, any out-of-range count immediately returns the game's normal "no target" result instead of reading past the list. Non-random targeting and valid lists of 0–12 targets work exactly as before.

## Installation and status

This fix installs automatically with the client framework (or via the server owner's client package or update) and takes effect after restarting the client. In SDGO Mod Manager it appears under **`内置修复`** (Built-in Fixes) as **`特殊目标随机选择保护`** with **`自动生效`** (Automatic) and no user settings.

For troubleshooting, click **`开发者选项`** (Developer Options) to temporarily toggle it off and restart the client.

## Logs and troubleshooting

This component only guards the consumer when reading the target list; it does not identify or repair whatever wrote a corrupted count or fix unrelated use-after-free bugs. Check `sdgo\logs\sdgo.log` to confirm activation on the supported client build.

## Technical details

When the random-selection flag is false, or when the signed count is between `0` and `12` inclusive, the guard forwards directly to the original function (preserving default-target lookup, random selection, target-state checks, virtual calls, return pointer, and output `Vec3`).

When the random-selection flag is true and the 32-bit signed count is `< 0` or `> 12` (checked without overflow-prone arithmetic, covering `INT_MIN` through `-1` and `13` through `INT_MAX`), the guard returns the native failure result—a `Vec3` with three positive-zero components—without division, remainder calculation, list access, or mutating the count or owner object. It binds only when the shipped function's entry bytes match the supported executable, and exposes a read-only observer for forwarded calls, rejected counts, and the last rejected value.
