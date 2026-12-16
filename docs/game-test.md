# Native GameTest

[简体中文](game-test.zh-CN.md) · [Back to the feature index](../README.md)

Optional development Mods, disabled by default. Test cases run inside the real client and server processes using normal business requests against a real server. The external runner prepares an isolated client copy, launches it, and collects JSON and JUnit XML results without operating the desktop.

| mod | host | part |
|---|---|---|
| `game_test_client` | client | runs native main-thread assertions, scenarios, and frame/state observers inside the test client |
| `game_test_server` | BattleServer | passively records battle lifecycle, HP loss, and death receipts for explicit test runs |
| `appearance_probe` | client | inspects native unit-appearance pages, saves, and rendering inside isolated `appearance` runs |

## Contents

- [Quick start](#quick-start)
- [FPS cap without account login](#fps-cap-without-account-login)
- [Isolated native backend and runtime policy](#isolated-native-backend-and-runtime-policy)
- [Battle and AI scenarios](#battle-and-ai-scenarios)
- [Page, shop, capsule, and unit scenarios](#page-shop-capsule-and-unit-scenarios)
  - [Native record ownership and shutdown](#native-record-ownership-and-shutdown)
- [Recording and review footage](#recording-and-review-footage)

## Quick start

Tests run against an existing local native test environment: a separate client copy, native servers, and a native SQL database, completely isolated from production and without Docker. Conflicting concurrent jobs copy the environment with dedicated ports and native SQL and remove the job copy afterwards. Ordinary tests bind existing private accounts and units; test runtimes and database copies stay local.

Installing the Mods alone never starts tests or alters normal play. In SDGO Mod Manager, the `game_test_client` developer settings are populated and hash-sealed automatically by `tools/game_test.py prepare` for each run rather than hand-edited in a player client.

A scenario sends a real request, waits for the real reply, and checks the resulting room, battle, and AI state without fabricating profiles, rooms, or replies. Missing steps, failed assertions, unhandled native errors, and timeouts fail the run.

Build the required targets first, use an existing normal client with PvP AI installed as the read-only template, ensure the isolated server enables `pvp_ai`, and run:

```powershell
python tools/game_test.py prepare --client-template D:\Games\SDGO --stage build/stage/Release --run-dir build/gametest/pvp --mode-sequence 1,3,9
python tools/game_test.py run --run-dir build/gametest/pvp --timeout 3600
```

Results are written under `receipts/report.json` and `receipts/junit.xml` in the run directory.

- Add `--create-test-account` to `prepare` only when creating the first persistent account profile; later runs reuse it.
- Pass `--reuse-client` with the same `run-dir` on subsequent runs to validate and reuse the stopped client with a new run UUID (requires `Send2Trash` in the developer environment; retired jobs move to the Recycle Bin). An archive baseline referenced by another capsule cannot be reused this way.
- To switch a stopped client to another existing test identity, combine `--reuse-client --rebind-existing-account --account-profile <existing-profile>` (requiring `registered` or `existing_account`, no registration retries, and binding the server observer to the new pilot ID).
- For generated default units, pass `--unit-presets <paired-publication>` during preparation or reuse before runtime hashes are sealed; never edit a sealed or running client.
- On Windows, reuse also checks the native executable name when the previous PID lacks a readable image path; a PID recycled into a different executable allows reuse, while an unknown identity or matching game executable blocks changes.

## FPS cap without account login

Build `game_test_client`, `fps_limit`, `sdgo_core`, `d3d9_shim`, and `sdgo_data`, then run the FPS matrix using a normal installed client as a read-only template:

```powershell
python tools/game_test_fps.py --client-template D:\Games\SDGO --stage build/stage/Release --work-dir build/fps-runs --results-dir build/fps-results
```

The matrix uses the private-desktop GameTest launcher, genuine D3D9 device, muted Miles audio, and loopback-only policy. It stops at the native login page without loading an account profile and clears saved login credentials in the copy, comparing disabled/configured-160 against enabled 30, 60, 120, and 160. Select the reachable local test backend with `--target-host` and `--login-port` (no account is created or submitted). Default whole-client timeout is 600 seconds (`--timeout` overrides it without changing sampling windows); background processes run at normal Windows priority so host CPU saturation does not starve native loading or timing samples.

Each run reads the real application's FPS field and initialized timer interval, then independently measures native update and successful D3D9 `Present` cadence against `QueryPerformanceCounter` in three three-second windows. Logic updates must stay within 80–110% of native 60 Hz regardless of render cap; successful `Present` calls must be positive, average at most 110% of the active cap, and maintain minimum spacing within scheduling jitter (larger of 0.5 ms and 10%). The production observer independently confirms both targets and period (enabled 30 must actually wait; the disabled control has no ceiling assertion; rendering below the ceiling is reported as measured).

The wrapper exports reports, native events, and quiet-runtime proofs, then removes each owned client copy after confirming exit. A single cap can also be tested with `game_test.py prepare --fps-cap 160` (or `--fps-mod-disabled` for the forced-60 control) followed by `run`. For a full native PvP regression, add `prepare --fps-gameplay-cap 160` to an existing-account battle run: after real AI movement is observed, it checks 60 Hz gameplay and requires rendering above 60 FPS when selecting a higher cap, then finishes normal battle, settlement, and return.

### Whole-battle timing and AI query diagnostics

- `LogNativePacketIngress=1` enables packet-entry diagnostics for random-loadout runs (default `0`; keep off when login recovery owns that native entry).
- Quiet PvP runs record successful native D3D9 `Present` intervals in `sdgo/gametest/present-timings.bin`. Validate after a battle with `python tools/game_test_frame_times.py --run-dir <prepared-run>` (reports PID, sequence, QPC intervals, p50/p95/p99, stall counts, and closing-boundary tail).
- `BattleAiPerformance=1` records passive per-unit activity; `LogDecisions=1` includes AI query costs; `GeometryBoundsAudit=1` runs original predicates for shape culls and logs the first mismatch (exclude audit runs from timing comparisons; compare identical rosters, AI counts, caps, topology, and host load, and verify bots did not stall).
- Optional `pvp_ai_performance_fixture` and `room_random_performance_fixture` fix the initial random seed only inside an explicit GameTest server session. Their DLLs output to `performance-fixtures`, never the ordinary stage or Release packages.

## Isolated native backend and runtime policy

### Reuse a local native backend

`tools/game_test_backend.py serve` starts an already configured local test server with its independent native SQL instance (no Docker, no per-retry database restore). `backend.json`, `private.json`, and SQL files must point to the same test copy; startup verifies the live SQL process and physical data-file paths.

Before resuming the SQL engine, the copied SQL launcher confines `.mdf`/`.ndf`/`.ldf` database-file operations to the marked test root (checking native NT file operations, resolved directory links, and hard-link counts, while rejecting registry-only redirect helpers and keeping Windows certificate-cache access intact). Initial copy relocation uses `start --master-only --relocate-from <marked-source-test-root>` to remap declared source DATA paths into the new copy's DATA directory without opening source files, after which the owned SQL process is stopped and started normally with every physical catalog path verified inside the new copy. Keep the task copy exclusive, copy SQL data only while its source engine is stopped, and never run shell commands through SQL.

Build the x64 helper separately and run its isolation test:

```powershell
cmake -S tools/native_sql -B build/native-sql -G "Visual Studio 17 2022" -A x64
cmake --build build/native-sql --config Release
ctest --test-dir build/native-sql -C Release --output-on-failure
```

Stage `winmm_shim`, `sdgo_core`, `sdgo_data`, `pvp_ai`, and `game_test_server` for the server (example assuming `127.93.0.1` and prepared private SQL config):

```powershell
python tools/game_test.py prepare --client-template D:\SDGO-Test\client --stage build/stage/Release --run-dir build/fps-probe --target-host 127.93.0.1 --login-port 5001 --fps-cap 160
python tools/game_test_backend.py serve --work D:\SDGO-Test\server --client-run build/fps-probe --stage build/stage/Release --startup-xml D:\SDGO-Test\server\ServerStartUp\ServerStartUp.xml --lifetime 1800
```

Selected Store/Chat/Agent dependencies launch before Battle hosts, with World last. Wait for each Battle's `Table Download OK.. Time Procedure Ready..` marker and `backend_ready` before launching clients (an open TCP port alone is insufficient). Authenticated server observers also require `serve --host-pilot-id <actual native pilot ID>`. Client-only scenarios can reuse a ready server session; restart owned services when candidate DLLs change, and stop with:

```powershell
python tools/game_test_backend.py stop --work D:\SDGO-Test\server
```

Verify owned processes exit; preserve the shared test copy, native SQL, existing accounts, and common assets; move passing temporary records and owned concurrent copies to the Recycle Bin while retaining failure diagnostics.

### Quiet desktop, audio, and network isolation

Tests default to a separate background desktop with BGM, effects, and voice muted in the copied client and checked independently (Miles WaveOut zero master gain). A dedicated graphics thread creates the real D3D9 device via one invisible, nonactivating proxy while game pages remain on the private desktop; fullscreen is rejected. If a locked input desktop denies read access, FPS and local direct PvP tests verify `WinSta0\Default` instead (requiring only that process's single hidden proxy while recording the actual input-desktop state as unknown). Logic-test profiles disable native postprocessing and set all five effect levels to zero; test visual quality separately in a visible client.

Default `--network-policy direct` disables inherited routing in the test copy, binds loopback only (`127.0.0.1:5001` by default, override with `--target-host` / `--login-port`), and verifies the TCP peer before login; pass `preserve` when testing FRP routes. Nonlocal quiet runs require preconfigured scoped firewall permissions and never trigger UAC prompts. Same-machine direct PvP resolves the local hostname to loopback inside the test process so peer-address advertisements match loopback UDP sockets without modifying system DNS.

### Account profiles and onboarding

Runs reuse `%LOCALAPPDATA%\SDGO-GameTest\account.ini` or `--account-profile`; only explicit `--create-test-account` creates a persistent profile without overwriting existing files. Login inventory paging finishes in its original scene before entering the hangar (waiting for the native initialized flag and full owned-unit scan). New-account setup covers nickname creation, leaving the beginner trial, first unit draw, and required confirmations before battles.

Account preparation scopes (`--bootstrap-only`, `--battleship-only`, `--gift-requests-only`, `--deck-only`) are not battle tests:

- Ship acquisition uses the native tutorial; `--deck-only` reads four genuinely owned UIDs from `[deck] unit_uid0`..`unit_uid3` and waits for genuine Save and GoOut replies.
- `--gift-requests-only` reads `[gift] body0`..`body3` or `page0/position0` for an existing recipient pilot nickname and waits for independent server processing evidence without directly granting currency or inventory.

Developers can also register main-thread tick-driven cases via [`game_test.h`](../include/sdgo/game_test.h).

## Battle and AI scenarios

### Ordinary PvP, room commands, and AI diagnostics

The `--mode-sequence 1,3,9` example tests normal, death match, and leader match in order (room creation, battle startup, AI assertions, normal settlement and return). Grid (`6`) and Tag (`7`) switch to the VS channel and validate an already-selected fleet (1–4 distinct owned units, included leader, at most 10 native points).

Useful PvP options and opt-in witnesses:

- `--ai-difficulty Hard --expected-ai 7`: seals native difficulty; `--ai-layout allied --expected-ai 6` tests 5 allied AI vs 1 enemy AI (requires a fresh observer session to fit the native title limit). `--ai-pool-level 1`–`5` with `--expected-ai 1` selects a pool (cannot combine with difficulty override).
- `--expected-ai 7 --ai-allies 0 --random-teams`: tests asymmetric random human teams against 7 opponents.
- `--expected-ai 7 --ai-allies 3 --ai-policy fill` or `--ai-allies 0 --ai-policy enemy` (optionally with `--ai-teams coop` or `versus`): tests `!ai fill`, `!ai enemy`, and team grouping while fitting the 20-byte sealed title.
- `--same-room-rematch`: verifies the human remains room host after settlement, plays a second complete battle in the same room (confirming all AI slots clear between settlements), and checks two complete lifecycles in the server report.
- `--play-unit-uid <uid>` equips an owned unit via the native hangar before page, PvP, or mission cases; `--random-loadout` exercises `!rand`.
- `--battle-map <MapNo>` with `--client-package` and `--include-mod map_catalog` selects an imported PvP map; `--launch-pad-witness` passively checks native forced-move flights (a human flies only when touching a pad) and `match_ai` server-relayed AI pad notices.
- `BattleAiBehavior=1` requires special-victim recovery, moving fire, and distant pursuit; `BattleAiActivity=1` checks per-bot target acquisition and active movement/attacks (failing 10 s of idle neutrality against a visible opponent); `BattleAiDeaths=1` records native death identities; `BattleAiTeleport=1` requires genuine AI teleport with changed position, preserved HP, and no destroy request.

### Player combat and special-attack probes

In plain co-op missions, `BattlePlayerCombat=1` uses mapped native movement, firing, and lock inputs bound to the real mission generation, room, pilot, and released control. Setting `BattlePlayerWeaponSlot` (`0`–`2`; default `-1` keeps current weapon) submits the native weapon change, waits for binding, and requires real ammunition consumption; this also works per actor in coordinated multiplayer sessions.

`BattlePlayerSpecial=1` with `BattlePlayerCombat=1` and `BattlePlayerWeaponSlot=-1` exercises special attacks as a declared test fixture: once a living enemy AI enters special weapon range (at least 300; doubled after 1 minute), it sets local `CUnit+0xBC8` SP to 30000 (its only gameplay write), triggers the mapped special-slot selection, and fires until the OC client Mod records special damage computation (retrying up to 10 times; 6 s bind / 20 s computation bounds). On the server, the dev-only `oc_special_server_probe` fixture (`tests/oc_special_server_probe.cpp`, loaded only in `TEST-ONLY.txt` trees when `game_test_backend.py serve` receives `--oc-special-probe <build>/Release/oc_special_server_probe.dll`) fills the host pilot's gauge before the `0x04BE` check at `0x4C3AEA`.

`prepare --oc-special` seals this into an `--oc-allocate` battle with special points (stat `5`), an existing `--play-unit-uid`, and 7 enemy / 0 allied AI (`--expected-ai 7 --ai-allies 0`; cannot combine with `--room-switch`, `--random-loadout`, or transform probes). `oc.special` checks OC gain `min(carried, 7950 - DamageSize)` and per-site formulas (`trunc((DamageSize + gain) × r)` melee, `(115 - 15c) × (DamageSize + gain) / 100` ranged, native additive bonus + gain for map specials) with `--oc-room`, and native behavior without `--oc-room`; `oc.stats` checks carried attack (`2`) and defense (`3`) deltas capped at 169.

### Mission smoke scenarios

`--mission-mode 5` or `8` runs bounded mission smoke checks (channel/mission admission, room creation, start, 3 level-2 wingmen, movement, targeting, and native combat observations; excludes mission clear, settlement, or active exit). For imported missions, `--mission-ai-count 0` observes enemy NPCs against the human without friendly wingmen (omitting `!ai`; pass the matching `--client-package` and verify payload/server revisions; enemy damage requires bound human HP-loss/death receipts).

### Directed native transformation paths

`prepare` / `reuse_prepared` accepts `unit_transform_steps=1..16` with an existing `play_unit_uid` for a full normal battle (mutually exclusive with Apsalus and generic two-form roundtrip options; seals `UnitDirectedTransforms` and `UnitTransformSteps`). The observer derives each next identity from the native record's `+316` field, sends the native transform request while alive, waits for the expected actor definition and released movement mode, and verifies mapped movement and primary attack. When locally denied, it waits for normal reload/cooldown rather than refilling ammo, and passively logs reply/notification error words and actor vs. registry targets via `match_ai`'s read-only event fanout.

When the loader sees matching `[run] id` and `SDGO_GAME_TEST_RUN`, it preserves the sealed candidate runtime instead of running normal Manager updates; startup-gate tests also set `SDGO_GAME_TEST_LAUNCH_GATE` to that same ID to exercise the Manager update path.

### Coordinated multiplayer

- **Imported mission co-op:** prepare two distinct existing-account runs with `--friends-only --mission-mode 5 --mission-game-mode-id <listed-id> --mission-ai-count 0`, launch both, and run `tools/game_test_mission_coop.py --host-run <host-run> --peer-run <peer-run> --output <report.json> --external-confirmation` (caller's isolated input driver confirms the invitation popup; optional `MapGateProbe` passively reads gate geometry and HP).
- **Friend campaign:** `--friends-only` opens a bounded command session driven by `tools/game_test_friends.py campaign --client-template D:\Games\SDGO --stage build/stage/Release --work-root build/friends/campaign --asset-baseline build/friends/passed-bootstrap --target-host <verified-loopback-address>` using stopped, passed baselines and profiles under `<work-root>/profiles`.
- **Multi-client PvP:** prepare one quiet `--friends-only` run per distinct account with `match_ai` on clients and `pvp_ai` + passive observer on the backend (at least 2 humans and 1 AI):

```powershell
python tools/game_test_multiplayer.py --host-run build/cohort/host --peer-run build/cohort/peer1 --peer-run build/cohort/peer2 --human-pilots 101,102,103 --server-events D:\SDGO-Test\server\Server\BattleServer4\sdgo\gametest\server-observer-events.jsonl --output build/cohort-result.json
```

Guests join the host's channel/room and complete real 3D Ready before Start. `--rounds 2` replays a second full battle in the same room (requiring fresh Ready requests and 12-slot cleanup on both settlements); `--slow-peer-pilot <id> --slow-peer-seconds 12` pauses only that guest process for 1–25 s before first Start to test delayed processing.

- **Passive server report:** run `tools/game_test_server_report.py --run-dir build/gametest/pvp --events <server-observer-events.jsonl> --host-pilot <pilot-id>` (repeat `--events` per Battle host) to write `receipts/server-report.json`.

## Page, shop, capsule, and unit scenarios

### Hangar, storage, and catalog pages

- `--pages-only`: checks authenticated unit-management, inventory readback, and both exchange previews + cancel (never confirms with candidates; not a battle test).
- `--pages-only --page-group hangar`: read-only hangar checks; add `--hangar-sort` to test live sort refresh without re-login, and `--hangar-confirm-gb` (task-owned/restored data only: dismantles units) to confirm one GB batch for duplicate level-1 unlocked candidates above `KeepCopies` (default 2).
- `--pages-only --page-group storage_gift`: confirms one storage claim batch across all pages in the active tab, then verifies `[gift_origin]` `gifted_uid` (shows sender/date strip) vs. `plain_uid` (no strip) on the unit-info page. `--capture-native-frames` saves two frames per passing page case under `visual/`.
- Capsule catalog checks read all five native catalog tables, verify machine 9301's list/confirmation currency source and collection price (no purchase), and check operator/AI/capsule/hangar/storage/6000-slot Mods. Developer observer toggles also include `VerifyActivityCapsuleFixes` (validates activity list/confirmation fixes) and `NewcomerDamageWitness` (records newcomer protection combat damage mitigation).

### Shop and collection quota checks

- Pass `--shop-assertions` and `--shop-display` with `--pages-only` to check stock names, rental/permanent labels, and buy/gift preview cancellation, plus native search (`FilterBtn` after opening search; `AllSerchRadio` alone opens an empty view).
- For an authorized one-shot purchase (`pages.shop.purchase`), set `[shop] Schema=1` and `Scope=OwnerPurchaseAssertions` with one enabled product, exact option ID/price/currency/validity, matching revisions, a registered account, and direct IPv4 loopback; full acceptance also requires SQL before/after receipts and a fresh login.
- For collection quota rejection, use the pages-only collection-draw scenario with `CollectionExpectedStatus=6040` in the copied observer and an already-exhausted quota in the isolated database (verifying native purchase rejection, no prize, and unchanged wallet/quota/prize box; keep default `0` for a successful draw/claim).
- **Capsule draw matrix (`--capsule-draw <spec.json>`):** with `--pages-only` and `--network-policy direct` on an existing loopback account, pass a sealed JSON file (`schema: 1`, `mode` in `fixed`, `coin`, `custom`, `activity`, `multipull_fixed`, `multipull_coin`, `multipull_activity`, `machine_id`, plus `coin_machine_id` for coin modes) to drive each native capsule machine dialog (`buying`, `ccBuy`, activity dialog, or `ModCapsuleTenBtn` 10-pull) and verify real server acknowledgement and result completion (`pages.capsule.draw.<mode>`).

### Pre-release basic gameplay gate (`tools/game_test_release_gate.py`)

Before publishing a formal release locally against an isolated loopback environment (remote CI/CD stays offline and never includes client binaries, server binaries, or test databases), orchestrate all four basic gameplay checks in one `--reuse-client` pipeline:

```powershell
python tools/game_test_release_gate.py `
  --gate-config <release-gate.json> `
  --client-template <client-template> `
  --stage build/stage/Release `
  --run-dir build/gametest/release-gate `
  --account-profile <account.ini> `
  --target-host 127.0.0.1 `
  --login-port 5001
```

Pass `--backend-work`, `--server-stage`, `--startup-xml`, and `--host-pilot-id` when letting the runner start and stop the isolated local backend automatically across phases. The gate fails loudly unless every required sub-gate passes (`fixed`, `coin`, `custom`, `activity`, `collection_draw`, `multipull_*` capsule draws, one-shot real `pages.shop.purchase`, `--mission-mode`, and multi-mode PvP `--mode-sequence 1,3,6,7,9`) and writes `release-gate-summary.json` plus per-step `report.json` / `junit.xml` receipts.

### Imported units, portraits, and acquisition

`prepare` / `reuse_prepared` accepts `unit_scenario` with `pages_only=True` and `play_unit_uid=<owned UID>` (pass `unit_package` or `capsule_package=<Manager deployment root>` before sealing):

- `{"schema": 1, "capture_frames": True}` (plus optional `"portraits": True`): exercises encyclopedia list, detail, alternate/base form, and close callbacks.
- `{"schema": 1, "presentation_target": <unit ID>, "detail_only": True}`: exercises encyclopedia list, detail, and close for acquisition-text checks without unrelated form switches.
- `"acquisition": {"kind": 1, "machine_id": ..., "unit_id": ...}` (`1` fixed, `3` custom): opens the real capsule model preview without buying.
- `"collection_preview": True` (plus optional `"activity_target": {"machine_id": ..., "price": ..., "currency": ...}`): opens collection/activity confirmation without buying; explicitly adding `"activity_draw": True` and `"reward_pairs": [[category, amount], ...]` executes at most one Buy callback.

### Early page and room navigation

- `unit_scenario={"schema": 1, "early_navigation": "catalog"}` (or `capsule`, `room`, `management` via `UnitBtn`) requests navigation from the first enabled control after login/onboarding and verifies target load and genuine return to the room list (or real 3D wait-room entry/exit for `room`).
- `early_navigation_before_inventory` (same four targets) clicks strictly while `CUnitInfo+0x20` is unset (failing if that timing window is missed) and verifies subsequent inventory completion, target readiness, and recovery.
- Adding `room_join_title` (1–20 byte ASCII title of an active Host client's room) with `early_navigation_before_inventory: "room"` verifies Guest room-row click deferral until pagination completes (`0x0734` deferred, `0x0550` handler, matching room IDs, app-18 guest model, native leave to app 6).
- `management` retries every 100 ms (up to 200 callbacks) while incomplete; `management_destination` (`my_room`, `capsule`, `shop`, `mission`) clicks after the first inventory page, or while that first request is in flight when `before_first_inventory_page: true`.

### Blueprint synthesis

`unit_scenario` with `schema: 1` and `blueprint: {recipe_id, book_uid}` (plus optional 3–5 `{unit_id, uid}` `materials`) exercises the native blueprint list, recipe, and material picker (including paging). Adding `synthesize: true` and `output_unit_id` consumes the isolated account's book and materials via confirmation (`0x09AD` / `0x07C9`), requiring independent SQL before/after receipts and a fresh login to confirm persistence.

### Native catalog occupancy

`unit_scenario` with `native_id_probe: {ids: [...], witness_unit_id: ..., require_absent: true}` checks up to 3072 unique IDs (`1`–`9999999`) read-only via the global-map lookup after verifying the witness unit, writing `native-id-occupancy.json` (keep separate from blueprint, portrait, acquisition, and capsule scopes).

### Native record ownership and shutdown

A sealed `native_record_lifecycle: {ids: [...]}` scope observes 1–16 exact records in a quiet `pages_only` run with an equipped instance, then posts `WM_CLOSE` to the owned game window and waits for clean exit on the original message loop. Both native final-release exit paths (`0` or `1`) must produce a complete native destruction receipt matching the sealed catalog bytes, five distinct allocation addresses, and one release per address (does not cover skill/funnel actor activation, battle, transform, death, or respawn cleanup).

### Extended room titles

`prepare --room-titles-only --include-mod room_titles` tests normal, AI, team, and mission room creation plus in-room rename in the 3D waiting room after a real login (against a local backend with matching `room_titles` Agent/Battle Mods). Each input receives 21 ASCII characters, >20 Chinese characters, and a 128-character title via real Win32 `EDIT` `WM_CHAR` messages processed by the native IME filter (read back from the game's edit box, retrying up to twice if delayed friend-chat initialization clears the shared box), followed by cancel/reopen, native leave, and server-confirmed full titles—ending with a long-title AI room start into `GAME_MAIN`. Inline rename sends one `Enter` or `Esc` to its verified native input query; legacy 2D team/co-op dialogs stay on offline C++/layout/protocol regressions.

### Unit appearance pages

`--pages-only --page-group appearance` uses `appearance_probe` and the companion appearance Mods to test native entry, server reads, editor display, and cancellation (prepare an existing unit and sticker stock before enabling real-save tests). Isolated `appearance_probe` also supports `SDGO_APPEARANCE_RGB_TEST=1` with `SDGO_RGB_ENTRY_TEST=1` (explicit RGB editing + cancel without saving), `SDGO_SURFACE_DEMO_DIR` (entry/exit animation frames), `SDGO_SURFACE_NATIVE_STICKERS=1` / `SDGO_SURFACE_NATIVE_THREE=1` (1 or 3 occupied native sticker slots via real mouse messages), and `SDGO_SURFACE_EXPECTED_DESIGN` (fresh-process reload comparison).

### OC inventory and EX entry regression

Build optional `oc_item_list_probe` and run `--pages-only --page-group oc_items --play-unit-uid <owned-unit-uid>`: `SDGO_OC_EX_INPUT=1` tests native mouse hit testing on the right Ex entry, ability confirmation, cancel, and close (requires an EX unit and modifier; sends no skill-change packet); `SDGO_OC_RETAINED_CARD=1` checks the retained success coupon with seven existing items on a challenge-eligible unit and cancels without consuming items.

## Recording and review footage

- **Visible SFX capture:** build `game_test_audio`, pass `--visible --sfx-only` to `prepare`, and run `python tools/game_test_record.py --run-dir build/gametest/pvp --output D:\Videos\SDGO-GameTest` (mutes BGM, keeps SFX, records up to 25 s per passed battle, deletes failed/silent/black clips).
- **Quiet raw/MKV capture:** set `SDGO_GAME_TEST_RECORD_DIR` before launch and control recording via `record.on` (line 1: clip name; optional line 2: exe-path filter). Copies backbuffers before `Present` up to 60 FPS (`SDGO_GAME_TEST_RECORD_FPS`), writing `<clip>_<pid>.raw` + `.idx` (convert with `python tools/game_test_recording.py convert <clip>_<pid>.idx --out clip.mp4 --fps 60`, `--size 1920:1080`) or piping directly to `SDGO_GAME_TEST_RECORD_FFMPEG` (`<clip>_<pid>.mkv`, `SDGO_GAME_TEST_RECORD_ENCODER` overrides `-c:v libx264 -preset veryfast -crf 16 -pix_fmt yuv420p`).
- **Footage review options:** `prepare --review-footage` keeps template post-processing at 1920x1080 (still hidden/silent); `BattleReviewCamera=1` (`BattleReviewCameraSeconds`, default 6; `BattleReviewPilot=0` cycles AI or alternates with a positive test pilot) points the tracking camera for visual review and asserts nothing.

### Short page demonstrations

With an isolated backend ready for a quiet page scenario, run:

```powershell
python -m tools.game_test_release_demo --run-dir build/gametest/hangar --output build/review/hangar
```

Records up to 20 seconds at up to 12 FPS on `case_begin`/`case_end` (pausing 3 seconds on completed read/preview pages). Review clips, crop account/deployment details, convert to WebP (`ffmpeg -i capture.mkv -t 12 -an -vf "fps=12,scale=900:-2" -c:v libwebp_anim -quality 76 -loop 0 demonstration.webp`), embed in the Mod's EN/ZH guide, and register in `docs/feature-demos.json`.
