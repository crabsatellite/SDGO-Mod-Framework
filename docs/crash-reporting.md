# Crash diagnostics archive and report dialog

[简体中文](crash-reporting.zh-CN.md) · [Back to the feature index](../README.md)

When the game client or a server process hits an unhandled native exception, `sdgo/core.dll` records a local offline diagnostics bundle before the process exits and (on interactive `GOnline` client sessions) shows a native Win32 crash diagnostics dialog.

## Output location and contents

Crash archives are written locally only (no data is ever uploaded over the network):

- Path: `sdgo\logs\crashes\crash-YYYYMMDD-HHMMSS-<host>-pid<pid>.zip`
- Included files:
  - `crash-summary.txt`: exception code/address/module+RVA, x86 registers, walked call stack, and loaded mod inventory across `official` (`sdgo\mods`), `owner` (`sdgo\owner-mods`), and `local` (`sdgo\local-mods`) tiers.
  - `crash-report.json`: structured summary, stack frames, mod versions, configuration SHA-256 digests, module bases, and DLL SHA-256 digests (`network_upload: false`).
  - `crash.dmp`: Windows MiniDump (`MiniDumpWriteDump` via `dbghelp.dll`).
  - `runtime-status.json`: `sdgo\local-state\runtime\<pid>.json` snapshot when present.
  - `recovered-errors.jsonl`: recoverable native lookup failures recorded by `native_data_guard` during the same session (when present).
  - `logs\sdgo.log` and `logs\sdgo.prev.log`: flushed session logs.

## Privacy sanitization

Before writing text summaries, JSON fields, or archived log copies, `sdgo/core.dll` masks:

- Local game root paths (`<GAME_DIR>`) and Windows user profile paths (`<USERPROFILE>`)
- Non-loopback IPv4 addresses (`<IPv4>`)
- `password=`, `pwd=`, `passwd=`, `token=`, and `secret=` values (`[REDACTED]`)

## Configuration (`sdgo\sdgo.ini`)

```ini
[crash]
enabled=1
dialog=1
include_minidump=1
max_archives=20
```

- Server hosts (`WorldServer`, `AgentServer`, `BattleServer`) and automated `GameTest` runs always suppress the modal dialog and exit cleanly after saving the `.zip` bundle.
- In interactive client crashes, clicking **打开诊断目录** highlights the saved `.zip` file in File Explorer and **复制摘要** copies the sanitized report text to the clipboard so players can send the archive to a server owner or developer directly.
