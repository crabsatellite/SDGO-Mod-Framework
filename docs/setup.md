# Install and configure

[中文](setup.zh-CN.md) · [Feature categories](../README.md)

Choose core fixes first, then add the gameplay or hosting features you need.
Install each feature on the hosts its guide lists. Multi-host features need matching
parts; server-only features such as new-account defaults need no player client Mod.

## Supported game builds

The framework is developed and tested against the SD Gundam Online Ultimate Repack published by Bilibili uploader
屮仔丿 ([video BV1Qa4y1z7eW](https://www.bilibili.com/video/BV1Qa4y1z7eW/)); both the client and the servers come from that pack. This project does not
distribute the pack or any game files.

| Executable | Target role | Known distribution |
|---|---|---|
| `GOnline.exe` | Game client | SD Gundam Online Ultimate Repack v1.2 (and its base client) |
| `BattleServer.exe` | Battle server (`BattleServer1..N`) | Same repack server bundle |
| `AgentServer.exe` | Agent relay server | Agent relay server (routes multiplayer traffic) |
| `WorldServer.exe` | World server | World server (login, pilots, hangar, shop, and match settlement) |

The framework only patches executables it can verify. If your executable is a different build, the framework still loads safely, logs that no matching symbol file was found, and keeps all Mods disabled so the game is unaffected. See [Other game builds](#other-game-builds) and [Technical details](#technical-details).

## Install

### Method 1: SDGO Mod Manager (Recommended)

1. Download `SDGO-ModFramework-<version>.zip` from the [latest release](https://github.com/crabsatellite/SDGO-Mod-Framework/releases/latest) and extract it, or open **0_更新与管理** if Manager is already in your client folder.
2. Close any running game client or server you plan to manage, launch **SDGO Mod Manager.exe**, and click **`添加目录`** (Add folder) to add your client folder (`GOnline.exe`) and any server folders (`BattleServer`, `AgentServer`, `WorldServer`).
3. Manager installs the framework automatically and lists available Mods under **`游戏功能`** (Game features). Use each card's switch—or **`分类总开关（排查问题用）`** (Category master switches, for troubleshooting) at the bottom—to turn features on or off.
4. For configurable features, click **`设置`** (Settings), adjust values, click **`保存设置`** (Save settings), and restart the corresponding game client or server for changes to take effect.

Players connecting to a server owner's package can import the owner's configuration under **`更新`** (Updates) -> **`玩家联机同步：安装并跟随服主配置`** (Player sync: install and follow owner config); see [owner updates](owner-updates.md).

For WorldServer new-account defaults (5,000 GB, 0 MB, Corporal 1, and at most one automatic starter unit gift), open **`游戏功能`** (Game features) on the WorldServer entry, select **`新账号默认配置`** (New account defaults) -> **`设置`** (Settings), click **`保存设置`** (Save settings), and restart WorldServer. Existing pilots and hangars keep their data; test with a fresh account (see [new-account starter profile](new-account-profile.md)).

### Method 2: PowerShell scripts (CLI)

Requirements: Windows with built-in Windows PowerShell 5.1 (no VC++ redistributable needed). Extract `SDGO-ModFramework-<version>.zip` and open PowerShell in the extracted folder.

#### Client

Close the game first, then run:

```powershell
powershell -ExecutionPolicy Bypass -File .\install_client.ps1 -GameDir "D:\Games\SDGO"
```

`-GameDir` is the folder containing `GOnline.exe`.

* Launch method does not matter (any launcher, shortcut, or `GOnline.exe` directly): Windows loads `d3d9.dll` from `GOnline.exe`'s folder.
* Existing mods and plugins (such as `dinput8.dll` + `SDPlus.dll` in the Ultimate Repack) keep working. If another `d3d9.dll` already exists, the installer renames it to `d3d9_chain.dll` and chains it.
* Re-running the script updates an existing install while preserving your enabled switches and changed settings. Pass `-OverwriteConfig` to restore bundled defaults.
* Manual copy: copy the contents of `client\` into the game folder next to `GOnline.exe` (overwrites bundled config files).
* Check: after starting the game, `sdgo\logs\sdgo.log` starts with `core: SDGO core started by d3d9 loader ...`, `symbols: N of N verified`, and one `loaded <mod>` line per active Mod.

#### Battle server

Needed only for features that run on BattleServer. Stop the battle servers, then run:

```powershell
powershell -ExecutionPolicy Bypass -File .\install_server.ps1 -ServerRoot "D:\SDGO-Server\Server"
```

`-ServerRoot` can be a single folder with `BattleServer.exe` or a parent folder containing `BattleServer1`, `BattleServer2`, and so on (use `-Only BattleServer3` to target one folder). Start the battle servers again afterwards. An existing `winmm.dll` is chained and existing settings are preserved.

#### Agent server

Use the same server installer with `-Role Agent` for FRP networking tools, server network safety, the relay log and room-view error fixes, extended room titles (`room_titles_agent`), and the Agent side of [friend unit gifts](friend-unit-gift.md):

```powershell
powershell -ExecutionPolicy Bypass -File .\install_server.ps1 -ServerRoot "D:\SDGO-Server\Server\AgentServer1" -Role Agent
```

Owner/player FRP profile setup is covered in the [FRP distribution guide](frp-distribution.md).

#### World server

Stop WorldServer first, then run with `-Role World`:

```powershell
powershell -ExecutionPolicy Bypass -File .\install_server.ps1 -ServerRoot "D:\SDGO-Server\Server\WorldServer" -Role World
```

Base and Full packages include the default-enabled World core fixes ([new-account policy](new-account-profile.md), [rank repair](rank-progression-fix.md), [server network safety](server-net-safety.md), and the server part of [friend list fix](friend-list-fix.md)). Full packages also include World gameplay features such as automatic hangar capacity, collection capsule, shop catalog, custom sticker catalog, Over Custom (`oc_custom_server`), and friend unit gifts (off until enabled in Manager). Restart WorldServer and verify `loaded` and `new-account defaults active` in `sdgo\logs\sdgo.log`.

To disable one feature, turn its switch off in Manager and restart the server. Use `-Role World -Uninstall` only when removing the entire World framework.

## Uninstall

To turn off a single Mod, toggle it off in Manager (or in **`分类总开关（排查问题用）`** (Category master switches, for troubleshooting) to disable a whole category) and restart the game or server.

To remove the entire framework from a folder:

```powershell
powershell -ExecutionPolicy Bypass -File .\install_client.ps1 -GameDir "D:\Games\SDGO" -Uninstall
powershell -ExecutionPolicy Bypass -File .\install_server.ps1 -ServerRoot "D:\SDGO-Server\Server" -Uninstall
```

This moves the loader DLL and `sdgo\` to the Recycle Bin and restores any chained `d3d9.dll` or `winmm.dll` to its original name.

## Troubleshooting

Diagnostics are written to `sdgo\logs\sdgo.log` next to the executable (the previous run is saved as `sdgo.prev.log`).

| Log message | Meaning |
|---|---|
| No `sdgo.log` created | The loader DLL did not run: it is missing next to the executable or was replaced by another program |
| `no symbol file for host ...` | Unsupported executable build; all Mods stay off and the game is unaffected |
| `symbol X rejected: byte +N is .., expected ..` | Bytes at that address differ (another patch or different build); Mods requiring `X` stay off |
| `required symbol X ...` / `0 of N mods active` | A Mod could not start because a required symbol failed verification |

Feature-specific messages are listed in each feature's guide.

## Technical details

### Host keys and symbol files

Each executable build has a PE *host key* formatted as `<exe name>-<TimeDateStamp>-<SizeOfImage>` and a matching file under `sdgo\symbols\`:

| Executable | Host key |
|---|---|
| `GOnline.exe` | `GOnline-54BE1568-00C97000` |
| `BattleServer.exe` | `BattleServer-548A891D-0046C000` |
| `AgentServer.exe` | `AgentServer-548A86BC-000D7000` |
| `WorldServer.exe` | `WorldServer-548A86E3-0010C000` |

The CLI install scripts print your executable's detected host key.

### Other game builds

A different `GOnline.exe`, `BattleServer.exe`, `AgentServer.exe`, or `WorldServer.exe` build requires its own `sdgo\symbols\<host key>.ini` with verified addresses and byte signatures for that build (see [symbol files](framework.md#symbol-files)). Until then, the framework loads and leaves every Mod disabled.

### Configuration files and package layout

Each host directory has `sdgo\sdgo.ini`:

| Section / Key | Meaning |
|---|---|
| `[core] log_level` | `0` debug, `1` info (default), `2` warn, `3` error |
| `[loader] chain_d3d9` / `chain_winmm` | Another DLL to forward to instead of the system copy, relative to the executable folder |
| `[categories] <category>=0` | Disable an entire category (`fixes`, `gameplay`, `network`, `development`) |
| `[features] <feature>=0` | Disable all Mods of a complete feature (for example `pvp-ai=0`) |
| `[mods] <id>=0` | Disable an individual Mod (for example `net_probe=0`) |
| `[crash]` | Local crash diagnostics (`enabled=1`, `dialog=1`, `include_minidump=1`, `max_archives=20`; see [crash reporting](crash-reporting.md)) |

Category and feature switches cannot force-enable a Mod whose own manifest is disabled. Diagnostics are off by default. Multi-host features require matching switches on each relevant host.

Mods with a separate `config.ini` read `[settings]` from `config.ini` first and fall back to `[settings]` in `mod.ini` when `config.ini` is absent. For example, new-account defaults live in `sdgo/mods/new_account_profile/config.ini`. Declared user config files and `sdgo/mods/<id>/` layout are preserved across updates. `CONTENTS.md` and `sdgo/catalog.json` record the features included in a package.

### Building from source

Requires Visual Studio 2022 (C++ tools), CMake 3.20+, and Python 3.10+ (for build tools). Both client and server targets are 32-bit (`Win32`):

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A Win32
cmake --build build --config Release
powershell -ExecutionPolicy Bypass -File tools\package.ps1     # outputs dist\SDGO-ModFramework-<version>.zip
```

The install scripts can also install directly from a build stage: `tools\install_client.ps1 -GameDir ... -Source build\stage\Release\client`.
