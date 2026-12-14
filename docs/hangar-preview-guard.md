# Hangar preview loading guard

[简体中文](hangar-preview-guard.zh-CN.md) · [Back to the feature index](../README.md)

Protects the native unit-list and main-hangar 3D preview paths against failed graphics buffer uploads or model load errors.

| mod | host | part |
|---|---|---|
| `hangar_preview_guard` | client | the whole feature |

## What it fixes

When a 3D unit preview fails to upload its vertex or index data or fails to load its model, the unpatched client can use an incomplete render object and crash.

With this fix active, failed uploads are cleanly rejected before activation: affected unit-list cells fall back to the game's existing 2D thumbnail while keeping inventory entries and selection intact, and the main hangar display follows its original empty-model branch so you can continue using the hangar normally. The fallback affects only the failed preview and does not touch model files, unit definitions, account data, inventory order, or graphics settings.

## Installation and status

This fix installs automatically with the client framework (or via the server owner's client package or update) and takes effect after restarting the client. In SDGO Mod Manager it appears under **`内置修复`** (Built-in Fixes) as **`机库三维预览加载保护`** with **`自动生效`** (Automatic) and no user settings.

For troubleshooting, click **`开发者选项`** (Developer Options) to temporarily toggle it off and restart the client.

## Logs and troubleshooting

Warnings in `sdgo\logs\sdgo.log` identify which preview cell or operation failed. This guard protects the scoped unit-list and main-hangar preview paths only; it does not intercept general heap frees, swallow unrelated access violations, or repair unrelated memory corruption, and not every graphics-driver or device-loss failure is recoverable.

## Technical details

Successful uploads execute the original native instructions unchanged. On failure inside a unit-list preview request or the verified main-hangar setter caller, the guard skips invalid copies and unmatched unlocks, completes native file parsing, releases the unregistered candidate resource via its original destructor, and reports load failure. Temporary strings, candidate models, renderer critical sections, and row jobs retain their native cleanup paths; the main-hangar caller retains responsibility for releasing its renderer lock and checking for a null model. Additionally, `RowDefinitionGate` skips unit-list preview row updates when a unit's definition is missing, and for `CUIRenderView3D` views (`view_clear_model` and `view_set_model`, including tooltip and detail previews), the guard acquires the view's recursive critical section (`+0x274`) and detaches its prior model pointer (`+0x250`) before running the native destructor.

Developers can read scoped failure, fallback, and cleanup counters via `sdgo/hangar_preview_guard_observer.h` (`SdgoHangarPreviewGuardGetStatusV1` and `SdgoHangarPreviewGuardGetStatusV2`). Test-only GPU fault injection (`MainHangarPreviewFault=1` in GameTest) belongs to GameTest rather than this production component.

Starting in 1.16.97, `hangar_preview_guard` also invokes the client's native zero-reference OBS and graphics resource collectors (`GarbageCollect_OBS` and `CResourceManager::GarbageCollect(5)`) immediately after each shop page refresh releases previous-page 3D preview models, reducing 32-bit memory growth when browsing large shop catalogs (inspired by community creator **孤独的厨二**, [Bilibili](https://space.bilibili.com/17327084)).
