# Framework reference

For people who build the framework or write mods. Installing is covered in the
[installation guide](setup.md); using each feature in its guide, linked from the README's
[feature categories](../README.md#core-fixes).

* [How the framework gets into the process](#how-the-framework-gets-into-the-process)
* [Folder layout and configuration](#folder-layout-and-configuration)
* [Symbol files](#symbol-files)
* [Mod manifest (mod.ini)](#mod-manifest-modini)
* [Mod API](#mod-api)
* [Writing a mod](#writing-a-mod)
* [Adding a feature](#adding-a-feature)
* [Building, testing, packaging](#building-testing-packaging)
* [Source tree](#source-tree)

## How the framework gets into the process

For tests that require the actual game rather than offline fixtures, see
[Native GameTest](game-test.md). Its optional provider ABI runs assertions on
the native main thread in separately copied instances and exports JSON/JUnit
results. The development Mods remain disabled in ordinary packages.

```
GOnline.exe      ── static import ──> d3d9.dll   (loader/d3d9)
BattleServer.exe ── static import ──> winmm.dll  (loader/winmm)
AgentServer.exe / WorldServer.exe ──> winmm.dll (same server loader)
        │  DllMain: redirect the exe's kernel32!GetSystemTimeAsFileTime import
        │  first CRT call (__security_init_cookie): restore it, then boot      (loader/common)
        ▼
  sdgo/core.dll  SdgoCoreInit(SdgoBoot*)                                      (core/)
        │  host key -> sdgo/symbols/<host key>.ini -> verify every entry
        │  sdgo/mods/*/mod.ini -> eligible mods sorted by order -> SdgoModLoad
        ▼
  sdgo/mods/<id>/<id>.dll
```

* The supported hosts import a DLL from their own folder at start-up (`d3d9.dll`, and
  `winmm.dll` for `timeGetTime`), so a DLL of that name next to the exe is loaded before
  any of the program's own code runs. Neither name is a Windows KnownDLL.
* The loader does two things. It forwards its exports to the real DLL (system32, or the DLL
  named by `[loader] chain_d3d9` / `chain_winmm` in `sdgo.ini`). And it starts the core.
  Loading other DLLs inside `DllMain` is unsafe, so `DllMain` only patches one import of the
  exe (`GetSystemTimeAsFileTime`, the MSVC CRT's first call). That first call runs on the
  main thread before `main`/`WinMain`; it restores the import and loads `sdgo\core.dll`. If
  the import is missing, the first forwarded call (`Direct3DCreate9` / `timeGetTime`) boots
  the core instead.
* Paths are always derived from the exe's location (`GetModuleFileName(NULL)`), never from the
  working directory, so launchers and shortcuts do not matter.
* The core computes the host key `<exe stem>-<TimeDateStamp>-<SizeOfImage>` from the
  running image, loads the matching symbol file, verifies it against the code in memory
  (after the loader, so other in-process patches are seen), sets up MinHook and loads the
  mods. Everything is logged to `sdgo\logs\sdgo.log`.
* Mods live for the whole process; there is no unload. If `SdgoModLoad` returns 0 or
  throws, the core removes every hook that mod installed (rollback).

## Folder layout and configuration

```
<exe folder>\
  d3d9.dll | winmm.dll          loader
  sdgo\
    core.dll
    sdgo.ini                    global settings
    catalog.json                installed feature & mod catalog
    symbols\<host key>.ini      one per supported exe build (files for other hosts are ignored)
    mods\<id>\mod.ini           official public mod manifest + [settings]
    mods\<id>\<id>.dll          (+ any files the mod reads, located with ModDirectory)
    mods\<id>\symbols.fragment.ini  optional symbols visible only to this Mod
    mods\<id>\config.ini        optional user settings, supported by the network mods
    owner-mods\<id>\            optional owner-distributed client mods (distribution=owner)
    local-mods\<id>\            optional local-only mods (distribution=local_only, never exported)
    local-state\                runtime status, client-runtime receipts, launch state
    logs\sdgo.log, sdgo.prev.log
    logs\crashes\               local offline crash diagnostics ZIPs and recovered-error logs
```

`sdgo.ini`:

```ini
[core]
log_level=1            ; 0 debug, 1 info, 2 warn, 3 error
[loader]
chain_d3d9=            ; forward to this DLL instead of system32 (relative to the exe folder)
chain_winmm=
[categories]
; gameplay=0           ; disable an entire category on this host
[features]
; pvp-ai=0             ; disable all mods belonging to one feature
[mods]
<id>=0                 ; disable a mod
[crash]
enabled=1              ; local offline crash diagnostics bundle (no network upload)
dialog=1               ; native Win32 report dialog on interactive client crashes
include_minidump=1
max_archives=20
```

## Symbol files

The core verifies every loaded entry before constructing a stable name index. Address lookup uses
that index for large tables and a direct scan for very small tables. Repeated calls allocate no strings;
rejected entries retain their rejection state, duplicate names retain the first entry, and returned
`Symbol` objects keep their original lifetime.

Mods never patch raw addresses. They ask the core for named symbols, and the core only hands
out addresses whose bytes match what was recorded for that exact build. A different build
or a conflicting patch therefore disables the mods that depend on the changed code, instead
of crashing the process.

The shared `sdgo/symbols/<host key>.ini` is the public symbol table. An independently
installed Mod may instead ship `symbols.fragment.ini` beside its `mod.ini`. The fragment is
loaded only for that Mod; its names are not visible to other Mods and it does not modify the
shared table. Its `[host]` section must give the exact executable `image`, `timestamp`, and
`size_of_image`. Every entry must verify. A wrong host, malformed or rejected entry, a
different definition for a shared name or address rejects the complete fragment and skips
that Mod. Repeating or renaming an equivalent shared binding is allowed for compatibility
with packages that already carry feature-specific aliases.

`symbols/<host key>.ini`:

```ini
[host]
image=GOnline.exe
timestamp=0x54BE1568
size_of_image=0x00C97000

; comments above an entry say what it is and how it was found
[CMissionMode.Init]
kind=code
rva=0x006D5830
expect=55 8B EC 6A FF 68 07 75 E0 00 64 A1 00 00 00 00
```

| key | meaning |
|---|---|
| `kind` | `code` (function start; `HookCode` and plain calls), `site` (verified instruction boundary; checks or `HookSite`), `slot` (a pointer in memory such as a vtable entry; `HookSlot`), `data` (an address of a global; not verified) |
| `rva` | address minus the preferred image base (0x00400000 for both hosts) |
| `expect` | at least 5 bytes expected at `rva`, hex, `??` for wildcards; required for `code` and `site` |
| `target_rva` | `slot` only: the rva the pointer must currently point to |

Rules:

* `BattleServer.exe` is relocatable (ASLR). Its `expect` bytes must not contain absolute
  addresses (immediates the loader relocates, such as SEH handler pushes or `mov eax,[global]`):
  pin only the position-independent prefix. `GOnline.exe` has no relocations.
* Other code in the process may patch the host at run time (the battle server's
  `SDBattlePlus.dll` detours at least one call site). The core verifies against memory, so
  such a patch rejects the symbol; pick a different hook point (see `battle.start_notify`).
* `tools/verify_symbols.py <exe>` checks a symbol file offline against the exe file.

Porting to another build: find each symbol in the new exe (the comments name the function,
its signature and how it is referenced), create `symbols/<new host key>.ini`, run
`verify_symbols.py`, and add the new host key to the `hosts=` line of each mod you ported.

## Mod manifest (mod.ini)

Bundled mods declare `distribution=public`, `category`, `feature`, `channel`, and `activation` in `[mod]` (enforced by `tools/distribution_guard.py`).
Categories are `fixes`, `gameplay`, `network`, and `development`; release channels
(`stable`, `beta`, `experimental`) are independent of category. Several mods can
share one feature id: for example `coop_ai` and `mission_ai` both belong to
`coop-wingmen`. Their category/channel/activation must agree.

`activation` (`automatic`, `room-title` or `manual`) is catalog metadata describing how players
reach a loaded feature. It never decides whether a DLL loads: loading depends only on `enabled`,
the `sdgo.ini` switches, `hosts`, `api` and `requires`, as described below. Every bundled Mod is a game
runtime DLL with exactly one install target. Manager-only owner tools are Manager providers
(`provider` in `manager.json`, or a contract under `manager/addons/`); they ship no game DLL and no
game host loads them.

`tools/mod_catalog.py` validates these declarations against CMake registration,
feature guides and both README category tables. Builds generate
`sdgo/catalog.json`; publishers use the same catalog for complete-feature package
selection. Unknown/incomplete bundled feature metadata fails validation rather
than silently appearing in a package. The runtime still accepts older third-party
manifests without these optional fields.

```ini
[mod]
id=my_mod                 ; folder name by default
distribution=public       ; public | owner | local_only (must match manager.json)
category=gameplay
feature=my-feature
channel=beta
activation=manual
name=My mod
version=1.0.0
api=1                     ; SDGO_API_VERSION the mod was built for
dll=my_mod.dll            ; default <folder>.dll
order=100                 ; load order, lower first
enabled=1                 ; 0 skips the mod (sdgo.ini [mods] my_mod=0 does the same)
hosts=GOnline-54BE1568-00C97000          ; comma list; the mod loads only into these
requires=CMissionMode.Init,lua.pcall     ; symbols that must verify, or the mod is skipped
files=rules.example.json              ; extra shipped data, also list in CMake FILES
runtime_files=host_helper.exe         ; optional generated EXE, staged by its build target
config_files=config.ini,roster.json    ; user-owned files to preserve during updates

[settings]
; free-form; read with SettingInt / SettingString
MySetting=1
```

A mod is loaded when it is enabled, its `api` is supported, the running host key is listed
in `hosts`, and every symbol in `requires` verified. The reason for skipping a mod is
logged.

List `symbols.fragment.ini` in `files=` when the Mod supplies Mod-specific native bindings. The
core checks the fragment before resolving `requires=` and before loading the DLL. A required
name resolves in the owning Mod's fragment first, then the shared table. Omitting the fragment
keeps the existing shared-table behavior.

`[categories] <category>=0` and `[features] <feature>=0` in `sdgo.ini` disable the
whole group on that host. They cannot override `enabled=0` or `[mods] <id>=0`.
All mod folders remain directly under `sdgo/mods`; category is metadata, not an
extra directory layer. The public ABI and mod IDs remain unchanged.

`files` lists additional payload files relative to the mod directory. `config_files`
lists user configuration files owned by that mod; updaters preserve existing ones
unless `-OverwriteConfig` is explicit. Shipped examples and code still update.
`runtime_files` declares generated native helper EXEs that are required beside a
mod, such as the shop catalog apply engine. The publisher validates their staged
presence and copies only declared files; they are never treated as user config.
Only relative config/data paths are allowed: no parent traversal, absolute paths,
DLLs or replacement manifests. Mods read their own data via `ModDirectory`; this
does not change the existing `[settings]` API or invent a new data format.


## Mod API

`include/sdgo/sdgo_api.h` (C ABI, stable; fields are only ever appended):

```c
SDGO_MOD_ENTRY      // extern "C" __declspec(dllexport) int __cdecl SdgoModLoad(const SdgoApi* api, SdgoMod* mod)
{
    // return nonzero when active; 0 rolls back every hook this mod installed
}
```

| member | purpose |
|---|---|
| `size`, `version` | size of the struct and API version of the running core (check `size` before using fields added later) |
| `host_key`, `host_base` | running host key and the exe's load address |
| `Log(mod, level, fmt, ...)` | printf-style line in `sdgo.log`, prefixed with the mod id |
| `Symbol(mod, name)` | address of a verified symbol, or NULL |
| `HookCode(mod, name, detour, &original)` | MinHook inline detour on a `kind=code` symbol |
| `HookSlot(mod, name, detour, &original)` | swap the pointer stored in a `kind=slot` symbol |
| `HookImport(mod, dll, function, detour, &original)` | replace an entry of the exe's import table |
| `SettingInt` / `SettingString(mod, key, default, ...)` | values from the mod's `[settings]` |
| `ModDirectory(mod)` | absolute folder of the mod |
| `HookSystemExport(mod, dll, function, detour, &original)` | optional API 1 extension: MinHook detour on a named export in an already loaded system DLL; `dll` is a wide basename, resolved in the system directory |
| `HookSite(mod, name, detour, &original)` | optional API 1 extension: detour at a verified `kind=site` instruction boundary; preserves the slot used by existing settlement mods |
| `FindRoomCommand(title, length, name, flags, &out)` | optional API 1 extension: bounded, case-insensitive room-title command lookup; arguments end at the next `!command` |
| `ConfigurationRevision(mod, out, out_size)` | optional API 1 extension: capture a revision hash before reading declared configuration inputs |
| `ConfigurationApplied(mod, revision)` | optional API 1 extension: acknowledge that exact revision after successful application; intervening file changes are refused (receipts record hashes, never setting values) |
| `process_initial_thread_id` | optional API 1 extension: process-initial thread captured during static loader attachment; zero when unavailable |

Check `api->size >= offsetof(SdgoApi, <field>) + sizeof(api-><field>)` (and a non-null function pointer when applicable) before reading any optional API 1 extension appended after `ModDirectory`.

An instruction site has no function-call ABI. Site detours preserve live registers, flags, stack and FP/SIMD state, then jump to the supplied trampoline, and share queued activation, ownership, and failed-load rollback with `HookCode`.

The initial-thread field is independent of the thread that later boots the core.
The loader captures it only during `DLL_PROCESS_ATTACH` with non-null
`lpvReserved`, following the Windows [load-time DLL entry contract](https://learn.microsoft.com/en-us/windows/win32/dlls/dllmain).
Dynamic loading and older loaders leave it zero. `sdgo::scripts::ProcessInitialThreadId(api)`
checks the field's extent before reading it; native initialization consumers must refuse an unavailable identity
instead of substituting their current thread. New cores continue accepting the
original `SdgoBoot` prefix from older loaders.

`HookImport` also matches ordinal imports using the dependency's exact export ordinal (not equality of potentially aliased function addresses). `HookSystemExport` does not load DLLs or resolve application-local DLLs; it shares ownership and rollback with `HookCode`, preserves an existing external detour in `original` when MinHook can relocate the entry, and requires the system DLL to remain loaded for the process lifetime.

`ConfigurationRevision` and `ConfigurationApplied` let configuration-consuming mods bind applied state to a specific configuration snapshot without storing setting values in receipts.

Rules: one owner per hook site (a second hook on the same site fails); install hooks in
`SdgoModLoad`, so a failed load can roll them back; detours run on whatever thread the host
calls them on, so guard shared state; keep detours exception-safe (the bundled mods wrap
game calls in `__try`/`__except`).

Room-title commands use the shared grammar in `include/sdgo/room_commands.h`.
Check the optional `FindRoomCommand` field's size before use, or call the SDK's
`sdgo::room_commands::Find`, which supplies the same parser on older cores. Each
whitespace-separated `!command` has its own argument span, ending before the next
`!` token, including unknown commands. Names are case-insensitive; numeric suffixes
such as `!ai3` require `SDGO_ROOM_COMMAND_ALLOW_COUNT`. The first valid matching
command wins. The parser does not modify titles or install hooks. This lets mods
compose `!rand !ai3 lv4` in either order without consuming each other's options.
AI options must stay inside the `!ai` span. Native room fields remain 20 bytes; optional
[extended titles](room-titles.md) provide the confirmed full UTF-8 title to updated consumers
through `sdgo/room_titles.h`. The command parser itself does not enlarge native fields.
See [the composition guide](room-commands.md) for examples.

`HookCode` hooks made while the mods load are switched on together right after the last mod
has loaded (`core: N code hooks switched on`), before the host's own code runs; `original`
works as soon as the call returns. `HookSystemExport` hooks take effect at once: other threads
(input methods, other injected DLLs) may run system code at any time. Switching them on one by one froze
every thread once per hook, about 70 ms each, and the game must reach `WinMain` within 3 s of
being started by `GUpdate.exe` (it opens the `9YOU SDGO` event there, which `GUpdate.exe`
closes after 3 s; without it the game exits silently). Keep `SdgoModLoad` short for the same
reason.

## Writing a mod

1. Add the symbols you need to the host's symbol file and verify them.
2. Create `mods/<id>/` with `<id>.cpp` and `mod.ini` (`hosts`, `requires`).
3. Register it in `CMakeLists.txt`:

   ```cmake
   sdgo_add_mod(my_mod DESCRIPTION "what it does" SOURCES mods/my_mod/my_mod.cpp)
   # battle server mods: sdgo_add_mod(my_mod SERVER DESCRIPTION ... SOURCES ...)
   # extra files copied next to the DLL: FILES script.lua
   ```

4. Build; the mod is staged into `build/stage/Release/client/sdgo/mods/<id>/` (or `server/`).

Minimal mod, a detour that logs each call:

```cpp
#include <windows.h>
#include "sdgo/sdgo_api.h"

namespace {
    const SdgoApi* g_api;
    SdgoMod* g_mod;
    using UpdateFn = void(__thiscall*)(void* self);
    UpdateFn g_original;

    void __fastcall Update(void* self, void* /*edx*/)
    {
        g_original(self);
        g_api->Log(g_mod, SDGO_LOG_DEBUG, "update %p", self);
    }
}

SDGO_MOD_ENTRY
{
    g_api = api;
    g_mod = mod;
    return api->HookSlot(mod, "CMissionMode.vtbl.Update", reinterpret_cast<void*>(&Update),
                         reinterpret_cast<void**>(&g_original));
}
```

Real examples: `ime_fix` (one import hook), `mission_ai` (code + vtable hooks, calls into the
game, runs Lua in the game's Lua 5.0 state), `coop_ai` (server side, calls game functions
under the game's own locks). Their internals are in the "How it works" section of
[coop-wingmen.md](coop-wingmen.md), [ime-fix.md](ime-fix.md), and
[findwindow-fix.md](findwindow-fix.md) (`HookSystemExport` on a user32 export, scoped by calling module).

## Adding a feature

A feature is what players see: one or more mods that work together, with one guide. The
build, the installers and the package handle any number of mods, so a new feature touches
only its own files plus the two READMEs.

1. **Symbols.** Add what the feature needs to `symbols/<host key>.ini` of each exe it runs in,
   with a comment above every entry, and check it with `tools/verify_symbols.py`
   (see [Symbol files](#symbol-files)).
2. **Mods.** One mod per program: `mods/<id>/<id>.cpp` and `mods/<id>/mod.ini`. A feature that
   needs both the client and the battle server has two mods, as the wingmen have `mission_ai`
   (client) and `coop_ai` (server).
   * `mod.ini`: a header comment saying what the mod does and which feature it belongs to,
     `hosts`, `requires`, and every setting with a comment above it.
   * An update installs the new `mod.ini` and writes back the player's `[mod] enabled` and
     every `[settings]` value that differs from it (`-OverwriteConfig` installs it as it is).
     The manifest, the comments and new keys reach every install; a value in the player's
     file stays, even an untouched old default, so a changed default reaches only new
     installs. Use a new key when existing installs must get the new value.
   * Give every setting the same default in code (`SettingInt(mod, key, default)`) as in
     `mod.ini`, so a missing key behaves the same.
   * A feature not meant for everyone starts with `enabled=0`.
3. **Build.** Register each mod in `CMakeLists.txt` with `sdgo_add_mod` (`SERVER` for the
   battle server, `FILES` for files the mod reads). It is staged into
   `build/stage/<config>/client` or `server`, and from there goes into the package and
   through the installers. List it in the commented `[mods]` block of `config/sdgo.ini`.
4. **Tests.** Checks that run without the game live next to the mod (`mods/<id>/test/`),
   like `mods/mission_ai/test/sim_mission.lua`.
5. **Guide.** Write `docs/<feature>.md` with the outline below; add `docs/<feature>.zh-CN.md`
   when the feature is meant for players.
6. **Catalog.** Declare the category, feature id, channel and activation in every
   participating `mod.ini`; list additional payload/config files when needed. Add
   one feature row to the matching category block in both READMEs, including all
   participating mod IDs, its guide and any Beta/experimental channel. Run
   `python tools/mod_catalog.py` to check build, documentation and distribution
   consistency. New NPC pools/random-unit gameplay belong to `gameplay`; hosting
   and connectivity belong to `network`; diagnostic modules start disabled.
7. **Manager contract (`mods/<id>/manager.json`).** Register how SDGO Mod Manager presents the mod and which settings it may edit (Manager never guesses writable INI keys):
   * Top-level fields: `schema_version` (`1`), `distribution` (`"public"`, matching `mod.ini`), `id` (folder name), `title` (Chinese UI card title), `category`, `hosts` (`["client" | "battle" | "agent" | "world"]`), `description`, and `presentation`:
     * `"automatic_fix"` — shown in **`内置修复`** (Built-in Fixes) with **`自动生效`** (Automatic) and no user settings.
     * `"configurable"` — shown in **`游戏功能`** (Game features) with an ON/OFF toggle and any declared settings.
     * `"diagnostic"` — developer diagnostic shown under **`游戏功能`** only when **`开发者选项`** (Developer Options) is toggled on.
   * `settings[]`: each entry declares `id`, `key`, `label`, `type` (`"boolean"`, `"integer"`, `"number"`, `"string"`, `"integer_list"`, or `"choice"`), `default`, `file` (`"mod.ini"` or `"config.ini"` with `section: "settings"`), `audience` (`"user"` for normal settings or `"developer"` hidden until **`开发者选项`** is enabled), and `activation` (`"restart_required"` or `"hot_reload"`).
8. **Version.** Bump `VERSION` and each changed mod's `version=` before packaging.

Guide outline (follow the Manager-first bilingual rules in [contributing.zh-CN.md](contributing.zh-CN.md); [coop-wingmen.md](coop-wingmen.md) is a complete example):

```markdown
# <Feature name>

[简体中文](<feature>.zh-CN.md) · [Back to the feature index](../README.md)

What the player or owner gets, in one paragraph.

| Component | Runs on | Role |
|---|---|---|
| `<id>` | client / battle server | what this mod does for the feature |

## Usage & Manager settings
Manager UI labels first, how to enable/trigger it, and when changes take effect.

## Troubleshooting
Symptom or log line -> cause and concrete fix.

## Technical details
Hook points, symbols, binary formats, raw INI keys, and automated tests.
```

## Building, testing, packaging

```bash
cmake -S . -B build -G "Visual Studio 17 2022" -A Win32
cmake --build build --config Release
```

* All DLLs link the CRT statically and import only system DLLs.
* `build/stage/Release/client/` and `.../server/` mirror the install targets.
* `tests/loader_test.ps1`: runs the client loader in a test exe and checks forwarding
  (plain, chained, self-chain refused) and that it starts the core.
* `launcher_handshake_test`: checks the supported client's native `9YOU SDGO` event,
  launcher shutdown during Mod loading, existing reset/signal semantics and handle cleanup.
* `tests/findwindow_fix_test.ps1`: runs the real core and `findwindow_fix` against a simulated
  SDPlus hook, and checks `HookSystemExport` and its rollback.
* `tests/install_test.ps1`: updates a throw-away install with both installers and checks that
  the new `mod.ini` arrives with the player's settings written back (no build needed).
* `mods/mission_ai/test/sim_mission.lua`: drives `mission_ai.lua` against a mock of the game's
  script API under real Lua 5.0 (`tools/lua50_host.c`, built against Lua 5.0.3 sources).
* `tools/verify_symbols.py <exe>`: offline check of a symbol file.
* `new_account_policy_test`: new/existing-account policy, gift limits and rollback.
  `tests/run_new_account_sql_test.py` is an opt-in actual-core/OLE DB fixture against
  owned test databases in an isolated native SQL instance; it checks enabled/configured/
  disabled behavior, preserved ownership and 64-bit unit identities; see the
  [developer tests](new-account-profile.md#developer-tests).
* `tools/package.ps1`: a full package by default; `-Edition Base` selects core fixes,
  and `-Features pvp-ai` selects the fixes plus that complete client/server feature.
  `-BuildDir` chooses the staged build and `-OutputDir` chooses a fresh destination.
  Existing output is not deleted. Each package includes `CONTENTS.md`, the selected
  catalog, both installers and their shared config-preservation helper. Stale mod
  folders, undeclared files, logs and user data do not enter a mod payload.
* `tools/install_client.ps1` / `install_server.ps1 -Source build/stage/Release/<tree>`:
  install straight from a build.

## Source tree

| path | contents |
|---|---|
| `loader/common` | early boot, chain loading (shared by both loaders) |
| `loader/d3d9`, `loader/winmm` | the two loader DLLs and their export lists |
| `core/` | host key, symbol files, hooks (MinHook), mod loading, crash diagnostics (`crash_reporter`/`crash_zip`), native resource/script/skill/form-graph/appearance helpers, sandboxed Lua 5.4 unit-script VM (`unit_script_vm.cpp`) |
| `include/sdgo/` | mod API (`sdgo_api.h`) and shared cross-mod ABI/format headers |
| `symbols/` | one verified symbol file per supported exe build |
| `mods/` | the runtime client/server mods (one folder each) |
| `manager/` | unified **SDGO Mod Manager** web UI, API, updaters, profile/owner-programme publishers, and providers |
| `owner/` | neutral owner-side compilers and protocol validators (units, capsules, maps, operators, stickers, collection capsule) |
| `backend/` | generic .NET shop service helper used by Manager |
| `distribution/` | public SQL & artifact ownership declarations (`artifact-ownership.json`) |
| `config/sdgo.ini` | default global settings |
| `docs/` | this reference, release notes (`docs/releases/`), feature demo registry (`feature-demos.json`), and bilingual feature guides (`<feature>.md`, `<feature>.zh-CN.md`) |
| `cmake/version.rc.in` | version resource of every DLL |
| `tests/`, `tools/` | C++/Python tests, GameTest harness, build/install/release scripts, distribution guard |
| `third_party/minhook` | MinHook 1.3.4, unmodified (BSD 2-Clause) |
| `third_party/lua` | Lua 5.4.7 pure core subset for sandboxed custom unit scripts (MIT) |
