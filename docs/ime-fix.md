# IME candidates and text commit

[简体中文](ime-fix.zh-CN.md) · [Back to the feature index](../README.md)

Restores Chinese IME candidate windows, prevents leftover pinyin letters after word selection, and preserves CJK committed-text lengths in the game's input boxes.

| mod | host | part |
|---|---|---|
| `ime_fix` | client | the whole feature |

## What it fixes

In the unpatched client, Windows Chinese input methods often fail to show their candidate window, leave trailing pinyin letters behind after you pick a word, or miscalculate how much text to replace when committing Chinese, Japanese, or Korean characters.

With this fix active, candidate selection (space/number keys), `Esc` cancellation, focus switching, and mixed Chinese/English or numeric typing all work directly inside the game's native input boxes. Committed characters replace only the original preedit range while valid English or numeric prefixes and suffixes stay intact. You do not need to switch IMEs, run an external launcher, or change Windows registry settings.

## Installation and status

This fix installs automatically with the client framework (or via the server owner's client package or update) and takes effect after restarting the client. In SDGO Mod Manager it appears under **`内置修复`** (Built-in Fixes) as **`中文输入法候选与提交修复`** with **`自动生效`** (Automatic) and no user settings.

For troubleshooting, click **`开发者选项`** (Developer Options) to temporarily toggle the fix off or open **`说明`** (Details) to enable the **`诊断日志`** (`Trace`) developer toggle; both changes take effect after restarting the client.

## Logs and troubleshooting

`Trace` in `sdgo\mods\ime_fix\mod.ini` (and under **`说明`** when developer info is shown) is off by default. Logs record only events and string lengths, never typed text:

- `native IME result erase count corrected`: the preedit replacement length was corrected cleanly.
- `preedit/display guard mismatch`: the displayed text did not match the recorded preedit range, so the fix stepped back and kept native handling; share that session's `sdgo\logs\sdgo.log` when reporting the issue.

## Technical details

- Corrects UTF-16 byte/character commit lengths only at the verified commit call site, leaving other system API calls untouched.
- Restores only the candidate UI bits requested for the game's hidden Chinese `EDIT` control while preserving other UI flags.
- Before a result or cancel message arrives, snapshots the old preedit string and updates the erase count at the verified result caller only when the caller, target objects, source, position, and UTF-16 contents match the displayed range exactly.
- Clears the native preedit cache via the game's own string function on composition end, handles nested messages independently, and avoids heuristic tail-scanning or trimming of English characters. Windows settings, keyboard layouts, and the server remain unchanged.

Implementation notes and native addresses: [windows-pinyin-input.md](investigations/windows-pinyin-input.md).
