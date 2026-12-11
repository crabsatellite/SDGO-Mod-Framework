# Random crash at game start

[简体中文](startup-crash-fix.zh-CN.md) · [Back to the feature index](../README.md)

Repairs two startup crashes involving the loading-screen unit and the Miles audio library.

| mod | host | part |
|---|---|---|
| `startup_crash_fix` | client | the whole feature |

## What it fixes

At startup, the game picks a loading screen at random, and some loading sets reference units that do not exist in the client's unit data. Previously, picking one of those sets crashed the game immediately on the loading screen or when clicking login.

With this fix active, any loading set whose unit is missing is replaced by the nearest loading set whose unit exists (searching earlier sets first, then later ones), so both the loading screen and the login animation always have a valid unit. Even if optional login-showcase fitting is unavailable, this startup crash protection stays active on the original loading selection.

When `SetCooperativeLevel` fails on the supported Miles build, its common cleanup now releases the DirectSound object once. Miles can continue through its own audio fallback. A successful DirectSound startup uses the normal driver.

## Installation and status

This fix installs automatically with the client framework (or via the server owner's client package or update) and takes effect after restarting the client. In SDGO Mod Manager it appears under **`内置修复`** (Built-in Fixes) as **`启动崩溃修复`** with **`自动生效`** (Automatic) and no user settings.

For troubleshooting, click **`开发者选项`** (Developer Options) to temporarily toggle it off, then restart the game.

## Logs and troubleshooting

On the first loading screen, `sdgo\logs\sdgo.log` lists any loading sets with missing units:

```text
startup_crash_fix: loading set <set id>: unit <unit id> is not in this client's unit data
startup_crash_fix: <N> loading sets, <M> with a missing unit
startup_crash_fix: loading set <set id> picked: its unit <unit id> is missing, set <set id> (unit <unit id>) shown instead
```

| log line | meaning |
|---|---|
| `N loading sets, M with a missing unit` | M of the N sets would have crashed when picked |
| `loading set ... picked: its unit ... is missing, set ... shown instead` | this launch would have crashed; the replacement set was shown instead |
| `... no set has a known unit; shown as the game would` | no valid replacement set exists in this client's data |
| `required symbol gate.show_set_unit ...` | unsupported client build; the mod stays off |
| `login showcase fitting unavailable; original startup crash protection remains active` | startup protection is active; update the framework to restore showcase fitting |
| `Miles DirectSound initialization cleanup verified` | The audio cleanup repair is active for this process |

## Technical details

During startup (`CGameApp::SetState`, `SERVICE_LOGO`), the gate loading screen (`0x0090C320`) chooses a loading set at random (`0x00904180`: grid data type 5, IDs from 27102 across sets with a unit, seeded by `srand(timeGetTime())`) and stores its ID at `+0x20E0`. It then iterates from 27101, invoking `0x008FE380` (`gate.show_set_unit`) for each unitless set and for the chosen set. For a set with a unit, that function looks up the unit in grid data type 2 (`0x0059D2B0`, `grid.find`), creates the model at `+0x207C`, and reads the unit name at `+0x264` without checking whether the lookup succeeded (causing an access violation at `0x008FE610`).

At login, `0x008FEE30` plays the animation of the set ID at `+0x20E0` on the model at `+0x207C`, also without null checks. The fix hooks `gate.show_set_unit` and writes the replacement set ID into `+0x20E0`. If the replacement precedes the picked set, the walk has already passed it and the mod displays it immediately; if it follows, the walk shows it when reached. Either way, exactly one valid unit is prepared. On the reference client, 2 of 9 loading sets have missing units: set 27106 (unit 25452) and set 27107 (unit 25454).
