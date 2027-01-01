# SDGO mod framework

Core fixes, gameplay extensions and management tools for SD Gundam Online clients and private servers.
Unofficial fan project; no game files are included. [简体中文](README.zh-CN.md)

[Installation](docs/setup.md) · [SDGO Mod Manager](docs/mod-manager.md) · [Latest release](https://github.com/crabsatellite/SDGO-Mod-Framework/releases/latest)

## Feature highlights

| [Three enhancement systems, one client](docs/over-custom.md) | [Capsule machine editor](docs/capsule-catalog.md) |
|:---:|:---:|
| [![Three enhancement systems, one client](docs/room-systems-demo.webp)](docs/over-custom.md) | [![Capsule machine editor](docs/capsule-editor-demo.webp)](docs/capsule-catalog.md) |
| OC, G改 1.0 and G改 2.0 coexist, selected per room. G改 1.0 requires owner rules. | Edit machine names, prices and pool weights; preview cards and save configuration. |

| [Unit import](docs/unit-import.md) | [Shop catalog management](docs/shop-catalog.md) |
|:---:|:---:|
| [![Unit import](docs/unit-import-demo.webp)](docs/unit-import.md) | [![Shop catalog management](docs/shop-catalog-demo.webp)](docs/shop-catalog.md) |
| Parse authoring packages, check forms and dependencies, and review shop and capsule icons. | Five built-in editable offer presets, listed on first binding an empty workspace; add further offers in Manager. |

| [PvP AI](docs/pvp-ai.md) | [Mission AI wingmen](docs/coop-wingmen.md) |
|:---:|:---:|
| [![PvP AI](docs/pvp-ai-demo.webp)](docs/pvp-ai.md) | [![Mission AI wingmen](docs/coop-wingmen-demo.webp)](docs/coop-wingmen.md) |
| AI opponents and teammates in native battles. | Cooperate with AI wingmen in missions. |

| [Operator and ability management](docs/operator-assistant.md) | [Hangar management](docs/hangar-manager.md) |
|:---:|:---:|
| [![Operator and ability management](docs/operator-manager-demo.webp)](docs/operator-assistant.md) | [![Hangar management](docs/hangar-manager-demo.webp)](docs/hangar-manager.md) |
| Configure operator appearance, abilities, supply drops and delivery. | Sort the hangar, preview duplicate-unit exchange on the unit-management page, and batch-clean duplicate blueprints for GB. |

[Gameplay](#gameplay-extensions) · [Player assistance](#player-assistance-and-interface) · [Owner content tools](#owner-management-and-content-editing) · [Networking and updates](#networking-and-updates) · [Core fixes](#core-fixes) · [Developer tools](#developer-tools)

## Get started

**Players:**

1. Prepare a compatible original client and open **SDGO Mod Manager.exe** from the framework package (or **0_更新与管理** at the top of the client folder).
2. Click **`添加目录`** (Add folder) to add your client directory, open **`更新`** (Updates) -> **`玩家联机同步：安装并跟随服主配置`** (Player sync: install and follow owner config), enter the server owner's configuration URL (or an offline profile file), and click **`一键安装／跟随服主配置`** (One-click install / follow owner config).
3. Launch `GOnline.exe` as usual: Manager displays update progress, verifies the installation, and starts the game while preserving your personal settings. See [installation and updates before launch](docs/owner-updates.md).

**Server owners:**

1. Open **0_更新与管理** at the top of the client folder or **SDGO Mod Manager.exe** from the framework package, and add your client and server directories with **`添加目录`** (Add folder).
2. The **`单机／官方默认`** (Solo / Official default) mode is used by default. In **`更新`** (Updates), select **`服主 DIY`** (Owner DIY) when you want to maintain configuration, custom content, and compatibility yourself.
3. [Owner programme packages](docs/owner-programmes.md) and [owner profiles](docs/owner-updates.md) publish custom patches and content separately while players follow one configuration address. Local-only addons stay on the owner's machine and are never packaged for players.

Compatibility is based on the **SD Gundam Online Ultimate Repack** published by Bilibili uploader 屮仔丿
([video BV1Qa4y1z7eW](https://www.bilibili.com/video/BV1Qa4y1z7eW/)). See [supported game builds](docs/setup.md#supported-game-builds) for executable versions.
This project does not distribute the original client or server.

Unlabeled features are **Stable**, the default Manager update channel. **Beta** means the basic workflow is still under development and requires the Beta update channel.
**Experimental** tools are developer diagnostics and are excluded from normal updates. Each guide covers settings, compatibility and troubleshooting.

## Gameplay extensions

Battle rules, AI, progression, rewards and interactions between players.

| Feature | Overview |
|---|---|
| [PvP AI](docs/pvp-ai.md) <!-- catalog: `pvp_ai`, `match_ai` --> | `!ai` adds opponents and teammates with native scoring, map deaths, life costs and assigned respawn points. Choose which side to fill or set exact counts |
| [Mission AI wingmen](docs/coop-wingmen.md) <!-- catalog: `coop_ai`, `mission_ai` --> | `!ai hard` selects Hard wingmen with the player life allowance; `!ai3 inf` allows unlimited AI respawns, with objective priority, tall-boss aim clamping, and idle V-formation escort |
| [PvE AI TAB roster](docs/pve-ai-scoreboard.md) <!-- catalog: `pve_ai_scoreboard` --> | Automatically shows registered AI teammates in the native PvE TAB roster, including names, units, kills, assists and points while alive or waiting to respawn |
| [Battle AI difficulty](docs/battle-ai.md) <!-- catalog: `battle_ai`, `battle_ai_server` --> | Easy, Medium, and Hard AI powered by a native C++ tactical policy engine: three unit archetypes, melee neutral and whiff-punish, live projectile dodging, squad rescue/pincer coordination, 3D vertical climb/perch tactics, and fall escape |
| [Ace AI pilots](docs/ace-ai.md) <!-- catalog: `ace_ai`, `ace_ai_server` --> | Give PvP AI and friendly mission wingmen a configurable chance to become named Ace pilots with server-authoritative difficulty, HP, ordinary-attack settings, and six tactical Ace personalities with rock-paper-scissors affinity when paired with Battle AI |
| [Mission behavior profiles](docs/mission-behavior.md) <!-- catalog: `mission_behavior`, `mission_behavior_server` --> | Choose original OC or current mission AI and spawn behavior, applied together to the client and every Battle channel |
| [Original mission life limits](docs/mission-lives.md) <!-- catalog: `mission_lives` --> | Set a separate life limit for each original co-op mission and difficulty in Manager |
| [AI pilot dialogue (optional)](docs/ai-dialogue.md) <!-- catalog: `ai_dialogue` --> | AI pilots speak lines and suggest tactics based on the battle and their character; your own DeepSeek key, off by default |
| [Per-round random loadouts](docs/room-random.md) <!-- catalog: `room_random`, `room_random_client` --> | Use `!rand` in the room title to draw each player’s sortie unit or battleship deck from their own hangar every round |
| [Complete PvP All Map](docs/all-maps.md) <!-- catalog: `all_maps` --> | Make the room's All Map choice draw from the complete native PvP map catalog while keeping mission-only maps in missions |
| [Wait-room host M-key quick random map](docs/waitroom-random-map.md) <!-- catalog: `waitroom_random_map` --> | Press `M` as a PvP wait-room host to immediately switch to another random playable map for the current mode |
| [Three enhancement systems, one client](docs/over-custom.md) <!-- catalog: `oc_custom_client`, `oc_custom_server`, `oc_custom_battle` --> | Choose OC, G改 1.0, or G改 2.0 per room while preserving each loadout separately. Supports OC allocation, challenges, EX abilities, retained coupons, and shared inspection radar/parts across players. Batch-use EXP cans or fill empty cans with GB from the factory’s sliding EXP panel |
| [Newcomer protection](docs/newcomer-protection.md) <!-- catalog: `newcomer_protection`, `newcomer_protection_client` --> | Server-selected players receive configurable HP and ordinary weapon damage multipliers in missions and PvP with automatic client HP bar sync; special attacks stay native and the roster stays private |
| [Friend unit gifts (optional)](docs/friend-unit-gift.md) <!-- catalog: `friend_unit_gift_client`, `friend_unit_gift_server` --> | Right-click an online or offline friend and pick a unit in unit management; the recipient accepts or returns it in Storage. Off until enabled by the server owner |
| [Unit appearance](docs/unit-appearance.md) <!-- catalog: `unit_appearance_client`, `unit_appearance_server` --> | Paint units with the native palette or RGB mode, and place up to 20 layered stickers with wrapping, adjustable wear, and configurable consumption; syncs to rooms and battles |
| [Collection capsule](docs/collection-capsule.md) <!-- catalog: `collection_capsule` --> | Missing-unit activity machine with configurable price and limits, an owner exclusion list, and encyclopedia acquisition hints that follow the live pool; 15 per week by default |
| [Capsule multi-draw](docs/capsule-multipull.md) <!-- catalog: `capsule_multipull_client`, `capsule_multipull_server` --> | Preview the price of 1–10 draws based on balance and collection quota. Each reward card shows its destination. The batch button keeps the native glow outside its edges on hover. Repeat draws wait for the last batch of units to sync. |
| [Quest claims and gift mail](docs/quest-gifts.md) <!-- catalog: `quest_gifts_client`, `quest_gifts_server` --> | Route selected quest items to system gifts, track delivery and keep native progress rules |
| [Reusable pilot equipment](docs/pilot-equipment.md) <!-- catalog: `pilot_equipment_client`, `pilot_equipment_server` --> | Equip and move server-configured reusable pilots with native skills across any owned units in the in-game Unit Detail viewport; protected across match settlement and dismantling, with battle awakening voice and 2.35s HUD cut-in banners |
| [Battle contribution rewards](docs/battle-rewards.md) <!-- catalog: `battle_rewards` --> | Contribution GB/MB, configurable human multipliers and optional per-account gathering rewards |
| [Daily double rewards](docs/daily-rewards.md) <!-- catalog: `daily_rewards` --> | Double battle GB and EXP in a daily window (default 18:00–22:00) |

<a id="long-room-title-commands"></a>

Combine gameplay and AI options in the room title; see [room-title commands](docs/room-commands.md).

## Player assistance and interface

Everyday frame-rate, display, hangar and claim controls.

| Feature | Overview |
|---|---|
| [FPS cap](docs/fps-limit.md) <!-- catalog: `fps_limit` --> | Raise the rendering ceiling while keeping native gameplay speed |
| [Native borderless display](docs/native-display.md) <!-- catalog: `native_display` --> | Monitor-sized menus, in-game resolution and window mode choices, widescreen battles and results, world shadows, refined materials and material packs, unit battle damage, collapsing buildings, per-map sky, weather, water and ambient sound, optional 2×/4× offscreen MSAA, independent HUD sizing, and custom local UI artwork |
| [Floating damage numbers](docs/damage-numbers.md) <!-- catalog: `damage_numbers` --> | Display floating real HP damage numbers (normal, heavy gold crit, optional self/ally/heal) above units in battle using the native digit atlas |
| [3D motion afterimages](docs/motion-echo.md) <!-- catalog: `motion_echo` --> | Render live 3D pose-captured afterimages during Trans-Am, MEPE, Hyper Mode, Wings of Light, and local-only stealth states |
| [Hangar manager](docs/hangar-manager.md) <!-- catalog: `hangar_manager` --> | Sort and exchange duplicate units (including imported units), track refresh progress with slow-connection recovery, and batch-clean duplicate or owned-unit blueprints for GB in the owner panel |
| [Storage claim all](docs/storage-claim.md) <!-- catalog: `storage_claim` --> | Claim every item or gift across all pages in the current Storage tab with one confirmation, continuing after the window closes |
| [Automatic hangar capacity](docs/hangar-capacity.md) <!-- catalog: `hangar_capacity` --> | Dynamically expand hangars from `1200` up to `6000` slots with headroom and cross-1200 paging (WorldServer) |
| [Chinese shop localization and search](docs/shop-localization.md) <!-- catalog: `shop_localization` --> | Translate names, descriptions and previews with Chinese search (bypassing the chat profanity filter on shop search and retaining submitted keywords); diagnose dictionary and content-text problems in Manager |
| [Chinese sticker names](docs/sticker-localization.md) <!-- catalog: `sticker_localization` --> | Independent localization of stock sticker names and all exact stock shop labels; authored and unknown names stay unchanged |
| [Chinese native interface text](docs/ui-localization.md) <!-- catalog: `ui_localization` --> | Translate stock Thai/Korean controls, acquisition descriptions and longer system messages; retain simple English and original artwork; custom text stays in content packages |
| [Unit acquisition sources](docs/acquisition-sources.md) <!-- catalog: `acquisition_sources` --> | Combine quest rewards, capsule, shop and adjutant sources with blueprint synthesis and acquisition; integrations are optional |
| [Unit Encyclopedia](docs/encyclopedia.md) | Search all forms by unit or weapon, save favorites and inspect radar charts, skills, quest rewards, blueprints and capsule pool shares |
| [Extended room titles](docs/room-titles.md) <!-- catalog: `room_titles`, `room_titles_agent`, `room_titles_server` --> | Enter up to 128 characters in normal, AI, team and mission room creation, settings and rename controls |
| [Login unit showcase](docs/login-showcase.md) <!-- catalog: `login_showcase` --> | Choose which units appear on the login screen: by grade, all, recently registered or a chosen list; SS/SR/SU by default |

## Owner management and content editing

Start with [import routes and content boundaries](docs/content-boundaries.md#choose-the-correct-custom-import-route).
Operator, map, unit/skill, blueprint, shop and capsule guides include step-by-step examples that
clearly separate source inputs, editable drafts, and player-ready packages.

Edit and publish server content in SDGO Mod Manager for players to install.

| Feature | Overview |
|---|---|
| [Shop catalog manager](docs/shop-catalog.md) <!-- catalog: `shop_catalog` --> | Five editable defaults, large-catalog paging and search, free identity allocation and shared-record collision protection (WorldServer) |
| [Capsule catalog editor](docs/capsule-catalog.md) <!-- catalog: `capsule_catalog` --> | Edit 35 default pools, prices, weights and acquisition routes. Compile activity rewards with more even spacing and apply paired client/server data. |
| [Custom sticker import](docs/sticker-import.md) <!-- catalog: `sticker_catalog` --> | Import transparent images, choose first-placement size and apply paired client/server definitions; includes a public editable example |
| [Unit family import](docs/unit-import.md) <!-- catalog: `unit_catalog`, `unit_catalog_server` --> | Import single, two-form, three-stage and directed multi-form packages with one-time quest reward records, conditional routes, data-driven combat mechanics (`combat-mechanics.bin`, including `SDGM` v2 hold-charge VFX/SFX and beam/shield pierce), and [sandboxed Lua custom unit scripts](docs/unit-scripts.md) (`unit-scripts.bin`), generate matching server form graphs and admission rules, compose [custom skills, icons and paired effect parameters](docs/unit-skill-import.md), and check parameters and weapon callback resources; includes public AR growth and BR armor-purge demo presets |
| [Map and mission import](docs/map-import.md) <!-- catalog: `map_catalog`, `map_catalog_server` --> | Import PvP maps and phased missions in Manager with walk-in cutscenes, commander reminders, guardian targets, gates, launch pads, emissive materials, point lights, drops, and model-floor collision ([PvP guide](docs/map-pvp-authoring.md)). Includes an OPEN map and 8-phase mission example |
| [Operator and ability management](docs/operator-assistant.md) <!-- catalog: `operator_catalog`, `operator_catalog_server` --> | Edit operator appearance, abilities, supply drops and shop drafts in Manager; import shareable packs and publish matching content |
| [AI mech catalog (optional)](docs/ai-catalog.md) <!-- catalog: `ai_catalog` --> | Add the server's sortie-ready units to the AI unit pools |
| [Announcements](docs/announcements.md) <!-- catalog: `announcements` --> | Show a news digest once at login; optional in-game owner notices by time and event |
| [Client resource capacity](docs/client-resource-capacity.md) <!-- catalog: `resource_worker` --> | Configure 4GB Large Address Aware (LAA) and use the 64-bit live resource worker for large map packages |
| [New-account starter settings](docs/new-account-profile.md) <!-- catalog: `new_account_profile` --> | Set starting currency, rank and unit gifts for new accounts |
| [Holiday and birthday gifts](docs/calendar-gifts.md) | Configure unit and item gifts for holidays, birthdays or chosen dates in Manager, delivered to eligible players through Storage |

## Networking and updates

Connect to a server, install programmes and follow the owner’s selected settings and content.

| Feature | Overview |
|---|---|
| [FRP connectivity](docs/frp-distribution.md) <!-- catalog: `net_route`, `agent_udp_pool` --> | Connect through the owner's Sakura FRP or other TCP/UDP forwarding |
| [Mod installation and updates](docs/mod-manager.md) | Install, enable and configure official or imported Mods in Manager; choose Stable or Beta updates |
| [Owner profiles and automatic updates](docs/owner-updates.md) | Import an owner configuration address for shared settings and custom content; launch only after update progress and verification finish |
| [Owner programme packages](docs/owner-programmes.md) | Lock the official baseline and owner patch versions, then deliver them with the owner’s content |

## Core fixes

Repairs for crashes, freezes, disconnected sessions and incorrect displays in existing features.

| Feature | Overview |
|---|---|
| [Overhead unit nameplate width fix](docs/nameplate-width-fix.md) <!-- catalog: `nameplate_width_fix` --> | Widen overhead battle nameplates when long unit names exceed 256 pixels |
| [Mission HUD timer synchronization](docs/mission-timer-sync.md) <!-- catalog: `mission_timer_sync` --> | Keep the upper-right mission timer aligned with the central red countdown and prevent mission script timers from wrapping across the top of the hour |
| [Mission cutscene control and player-list fix](docs/mission-cutscene-fix.md) <!-- catalog: `mission_cutscene_fix` --> | Restore player controls after natural mission stage cutscenes and guard duplicate player-list entries and null phase hides |
| [HP-gated passive skill lifecycle fix](docs/skill-lifecycle-fix.md) <!-- catalog: `skill_lifecycle_fix` --> | Deactivate HP-threshold passive skills after respawn/healing above threshold and clean up skills at zero HP |
| [IME candidates and commit fix](docs/ime-fix.md) <!-- catalog: `ime_fix` --> | Restore Chinese candidates and replace the old preedit range without residual letters |
| [Input method freeze fix](docs/findwindow-fix.md) <!-- catalog: `findwindow_fix` --> | Stop input methods such as iFlytek from freezing or crashing the repack client |
| [Startup crash fix](docs/startup-crash-fix.md) <!-- catalog: `startup_crash_fix` --> | Repair loading-screen crashes from missing units and repeated DirectSound cleanup |
| [Wait-room window initialization guard](docs/waitroom-window-fix.md) <!-- catalog: `waitroom_window_fix` --> | Fix the client sometimes closing right after a room is created |
| [Native data and lifecycle guards](docs/native-data-guard.md) <!-- catalog: `native_data_guard` --> | Wait for initial inventory before navigation or room entry, guard missing data and beam hit bounds, and save error reports for missing projectile records |
| [Hangar preview loading guard](docs/hangar-preview-guard.md) <!-- catalog: `hangar_preview_guard` --> | Safely reject failed unit-list and main-hangar GPU loads, retain native thumbnails or the empty-model branch, and trigger zero-ref GPU/OBS resource GC on shop page flips to curb 32-bit memory growth |
| [Special-target selection guard](docs/special-target-guard.md) <!-- catalog: `special_target_guard` --> | Reject an invalid random target count through the existing native failure result |
| [Scene registration lifecycle fix](docs/scene-lifecycle-fix.md) <!-- catalog: `scene_lifecycle_fix` --> | Fix an occasional cleanup crash after a scene object moves to another area |
| [Multiplayer loading synchronization](docs/loading-sync-fix.md) <!-- catalog: `loading_sync_fix` --> | Fix multiplayer starts that occasionally hang on the loading screen (BattleServer) |
| [Native login recovery](docs/login-recovery.md) <!-- catalog: `login_recovery`, `login_recovery_client` --> | When a reconnect after a dropped connection is refused or stalls, clear the old session and retry a limited number of times |
| [Friend list fix](docs/friend-list-fix.md) <!-- catalog: `friend_list_fix`, `friend_list_client_fix` --> | Keep offline friends, current names and ranks with wider pilot-name columns; Chinese actions in the home USER LIST and the built-in messenger |
| [Missing-animation transform input fix](docs/transform-input-fix.md) <!-- catalog: `transform_input_fix` --> | Recover the native transform exit for Apsalus III and verified imported chains with missing transition animations |
| [Battle rank regression fix](docs/rank-progression-fix.md) <!-- catalog: `rank_progression_fix` --> | Stop battle settlement from lowering a pilot's rank (WorldServer) |
| [Lobby, battle, and result music picker](docs/lobby-music-fix.md) <!-- catalog: `lobby_music_fix` --> | Restore the lobby music on first login and optionally pick custom `.mp3` or `random` BGM tracks for lobby, battle, and result screens |
| [Activity capsule currency](docs/capsule-currency-fix.md) <!-- catalog: `capsule_currency_fix` --> | Show machine 9301 as 99 coins in the list and purchase confirmation |
| [Shop rental and Unicode labels](docs/shop-labels.md) <!-- catalog: `shop_labels` --> | Readable rental/permanent labels, numeric quantities and Chinese shop options |
| [Chinese shop artwork labels](docs/shop-art-localization.md) <!-- catalog: `shop_art_localization` --> | Translate rank text baked into supported paint artwork |
| [Agent relay log fix](docs/agent-relay-log-fix.md) <!-- catalog: `agent_relay_log_fix` --> | Fix an Agent relay log that reads invalid memory |
| [Agent room-view error forwarding](docs/agent-room-view-error-fix.md) <!-- catalog: `agent_room_view_error_fix` --> | Fix unrelated error pop-ups during room actions (AgentServer) |
| [Server network pool & Agent decrypt safety](docs/server-net-safety.md) <!-- catalog: `server_net_safety` --> | Serialize shared send-buffer pools on Agent/World and isolate per-thread Agent decrypt buffers for concurrent players |
| [Local crash diagnostics bundle](docs/crash-reporting.md) | Capture MiniDump, flushed logs, sanitized report and mod-tier inventory into `sdgo\logs\crashes\*.zip` with a local report dialog |

## Developer tools

Protocol analysis, troubleshooting and native automated tests for developers.

| Feature | Overview |
|---|---|
| [Packet logger](docs/net-probe.md) <!-- catalog: `net_probe` --> | Log the client's outgoing packets for protocol work |
| [Capsule price probe (Experimental)](docs/capsule-price-probe.md) <!-- catalog: `capsule_price_probe` --> | Read-only log of capsule list price label refreshes |
| [Native GameTest (Experimental)](docs/game-test.md) <!-- catalog: `appearance_probe`, `game_test_client`, `game_test_server` --> | Native login, room entry, Ready, single-client and coordinated multiplayer battles, and page checks |

## Project documentation

[Build and developer API](docs/framework.md) · [Contribution and AI disclosure rules](docs/contributing.zh-CN.md) · [Setup and troubleshooting](docs/setup.md)

MIT: [LICENSE](LICENSE). Third-party notices: [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).

See [content ownership](docs/content-boundaries.md) for framework SQL, owner definitions and private/runtime data boundaries.
