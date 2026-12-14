# Native data and lifecycle guards

[简体中文](native-data-guard.zh-CN.md) · [Back to the feature index](../README.md)

Prevents client crashes caused by missing unit data or premature page/room actions during login inventory sync, and keeps crash reports accurate.

| mod | host | part |
|---|---|---|
| `native_data_guard` | client | the whole feature |

## What it fixes

The client mod `native_data_guard` guards several native data and UI-lifecycle paths that can crash or disconnect the unpatched game:

- **Missing projectile records.** If a battle animation requests an unavailable record or the lookup returns an empty result, the client releases the temporary list through its normal cleanup path and continues processing animations. Valid records use the original animation logic.
- **Funnel mount names:** accepts only valid mount indices 1–6; invalid indices return an empty name instead of reading past the table.
- **Multi-target beam damage:** ends hit settlement cleanly when a piercing beam hits more than 12 targets instead of crashing out of bounds.
- **Missing unit names, weapon masks, and info records:** displays `未命名` (unnamed) when a name record is missing, skips missing unit definitions on `weapon_mask_primary` / `weapon_mask_alternate` lookups, skips a detail-page refresh when a unit's primary record is unavailable, and keeps the default percentage when a derived record is missing.
- **Incomplete model metadata:** allows base-model loading to finish normally when optional transform metadata is absent, and skips missing optional decal-material slots across unit previews (encyclopedia, capsule previews, and similar pages).
- **Room camera bounds:** constrains room camera selection to indices 0–29 and skips frame updates while the camera model or state is not ready.
- **Unit management & login inventory sync:** prevents crashes while unit management waits for data, and makes bottom-bar navigation, top channel buttons, the encyclopedia, My Room (once pagination starts), and room-list joins wait until initial login inventory sync finishes—preventing duplicate requests and the "abnormal game environment" shutdown warning. Changing pages or sessions cancels stale pending requests.
- **Accurate crash reports:** isolates stack-walking context changes so crash logs record the original exception address, access type, registers, and live instruction bytes at the fault site.

These guards do not supply missing models, add units, change weapons, or alter battle rewards; unrelated crashes still require separate investigation.

## Installation and status

This fix installs automatically with the client framework (or via the server owner's client package or update) and takes effect after restarting the client. In SDGO Mod Manager it appears under **`内置修复`** (Built-in Fixes) as **`原生数据与生命周期崩溃修复`** with **`自动生效`** (Automatic) and no user settings.

It targets `GOnline-54BE1568-00C97000` and verifies all required instruction signatures before activating; unsupported builds or conflicting patches are skipped. For troubleshooting, click **`开发者选项`** (Developer Options) to temporarily toggle it off and restart the client.

## Logs and troubleshooting

When a projectile lookup fails, the client immediately writes a local error record to `sdgo/logs/crashes/recovered-*.jsonl` and continues playing. Each entry includes UTC time, process and thread IDs, game state, lookup site, table kind, missing ID, reason and session event number. Search for the same `record_id` to identify recurring errors and check the referring unit scripts, data and resources.

If the same process later crashes, its diagnostic ZIP includes `recovered-errors.jsonl`. The file limit is 8 MiB per process. If the file is full or a write fails, `sdgo.log` records the missing ID with `report=write_failed_or_full`.

- `native data guards active`: confirms activation in `sdgo\logs\sdgo.log`.
- `base information unavailable`: a detail-page refresh was skipped for a unit whose primary record was missing (logged with the unit ID). Reselect the unit after loading finishes; if it persists, the server owner needs to check that unit's client resources.
- `wait-room camera sample` / `wait-room camera data is not ready`: bounded warnings when an out-of-range camera index was rejected or a camera frame was deferred.
- For any remaining crash, keep the native exception log together with both `sdgo\logs\sdgo.log` and `sdgo\logs\sdgo.prev.log` before restarting repeatedly, and verify timestamps match the current installation.

## Technical details

- **Funnel mount check:** a signature-checked two-byte branch fix corrects the original `OR` condition so signed indices outside 1–6 take the existing empty-result path.
- **Display names:** return-address-scoped preflights reproduce the native type-2/type-24 key and substitute a packed immutable text record (`未命名`) at byte 13 on misses.
- **Model & derived-record guards:** the model-loading guard preserves the live x86 context and jumps to the original finalizers when the optional transform record is null; the info-page guard supplies a zero record to the displaced read so the existing zero-denominator branch runs.
- **Whole-detail entry:** preflights the primary type-2 key at receiver `+0x114` using the native silent lookup and returns early without mutating the receiver when absent (preventing null reads at `+0x13C` in transform mode or downstream readers), with no failure latch so later valid callbacks succeed.
- **Unit-management lifecycle & exception context:** clones deferred messages via the native clone virtual on dispatch, deep-copies on service copy, and releases pending copies on replacement or teardown. Exception reporting redirects `DBGHELP!StackWalk`'s `ContextRecord` to a thread-local copy so pre-walk registers remain intact, while capturing readable live host bytes and bounded model-node dispatch pointers when applicable.
- **Material & room-camera guards:** validates the two native `CModel` vector triplets and skips only unavailable decal slots before the original loop increment; both the 30-sample camera setter and frame update enforce `0..29` and require a valid camera model.
- **Initial inventory & room-join boundary:** reads `CUnitInfo+0x20` to defer bottom-bar, encyclopedia, My Room (post-cursor-advance), and room-row join actions, storing only application/inventory/page identities (plus room ID for joins) rather than widget or list-index pointers, and resolving live targets on completion.
- **Multi-target beam bank & observers:** checks the accumulated count in the shared 12-entry damage/message bank before the second sorted actor pass writes damage, jumping to the original finish path when full. Read-only observer exports `SdgoNativeDataGuardGetStatusV1` through `V6` and `SdgoNativeBeamTargetGuardGetStatusV1` report guard counters without mutating game state.
