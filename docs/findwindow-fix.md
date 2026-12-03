# General input method fix (FindWindowW)

[简体中文](findwindow-fix.zh-CN.md) · [Back to the feature index](../README.md)

Stops input methods from freezing or crashing the repack client by restoring normal window lookup for external DLLs while keeping the game's own multi-client behavior intact.

| mod | host | part |
|---|---|---|
| `findwindow_fix` | client | the whole feature |

Independent of [`ime_fix`](ime-fix.md), which fixes how the game reads committed text.

![Using an input method in the lobby](findwindow-fix-ime.png)

## What it fixes

The repack's localization plugin `SDPlus.dll` replaces Windows' `FindWindowW` function with a stub that never actually searches for windows. It only answers the game's own single-instance check (so multiple clients can run at once); any other caller gets a fake handle, or crashes when passing a `NULL` or atom class name.

Input methods run inside the game process. Any input method that looks up a helper window (such as iFlytek looking for `iFlyPlatform.exe`) ends up sending its startup request to that fake handle and freezes on the UI thread forever. Input methods that never look up a window (such as Microsoft Pinyin) were unaffected.

With this fix active, calls from `GOnline.exe` and `SDPlus.dll` keep `SDPlus.dll`'s behavior so multi-client launches continue working, while every other caller—regardless of input method or DLL—receives normal top-level window lookup.

## Installation and status

This fix installs automatically with the client framework (it requires the matching `sdgo\core.dll` for `HookSystemExport`) and takes effect after restarting the client. In SDGO Mod Manager it appears under **`内置修复`** (Built-in Fixes) as **`输入法兼容修复`** with **`自动生效`** (Automatic) and no user settings.

For troubleshooting, click **`开发者选项`** (Developer Options) to temporarily toggle it off (writing `findwindow_fix=0` under `[mods]` in `sdgo\sdgo.ini`) or open **`说明`** (Details) to enable **`诊断日志`** (`Trace`, which logs the returned handle for every external lookup instead of only the first one—without window names); restart the client to apply.

## Logs and troubleshooting

```text
findwindow_fix: hooked system export user32.dll!FindWindowW
findwindow_fix: ready: normal FindWindowW for every caller except GOnline.exe and SDPlus.dll
findwindow_fix: window lookup for an external caller: 000105DC
```

| log line | meaning |
|---|---|
| `window lookup for an external caller: ...` | a DLL other than the game looked up a window and received a real handle |
| `core lacks HookSystemExport` | `sdgo\core.dll` is older than the mod; reinstall the whole client package |
| `SDPlus.dll is not loaded; nothing to fix` | this client folder has no `SDPlus.dll`, so window lookup is unbroken and the mod stays off |
| `hook system export user32.dll!FindWindowW failed: ...` | another mod already owns that hook |

This fix covers window lookup only; if an input method still freezes the game, another cause is involved.

## Technical details

`SDPlus.dll` is imported by the repack's `GOnline.exe` and patches `user32!FindWindowW` with the routine at `SDPlus.dll+0x3020`:

- Class `_GONLINE_` with title `Gundam Online` returns `NULL` ("not running").
- Any other query returns `-1` or `+1` (the sign of a string comparison) rather than a window handle.
- A `NULL` or atom class name is dereferenced as a string and crashes.

`GOnline.exe` calls `FindWindowW` once, at `0x004914F6`, with that exact class and title for its single-instance check.

`findwindow_fix` detours `user32.dll!FindWindowW` via `HookSystemExport` (MinHook), so the trampoline preserves `SDPlus.dll`'s patch as the prior hook. At load time it records the address ranges of `GOnline.exe` and `SDPlus.dll` and dispatches by each call's return address:

- Calls from those two modules go to `SDPlus.dll`'s routine.
- All other callers (including later-loaded DLLs and generated code) use `FindWindowExW(GetDesktopWindow(), NULL, class, title)`: top-level windows only, keeping standard `NULL`/atom behavior and preserving `GetLastError()`.

`SDPlus.dll` also patches `MultiByteToWideChar` and `WideCharToMultiByte` solely to remap code page 874 (Thai); other code pages pass through unchanged.

Developer test: after building, `tests/findwindow_fix_test.ps1` exercises the core and mod on a private desktop against a copy of `SDPlus.dll`'s routine using caller fixtures `SDPlus.dll` and `generic_input_method.dll`.
