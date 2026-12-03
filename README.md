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
| Configure operator appearance, abilities, supply drops and delivery. | Sort the hangar and preview duplicate-unit exchange on the unit-management page. |

[Gameplay](#gameplay-extensions) · [Player assistance](#player-assistance-and-interface) · [Owner content tools](#owner-management-and-content-editing) · [Networking and updates](#networking-and-updates) · [Core fixes](#core-fixes) · [Developer tools](#developer-tools)

## Get started

**Players:** obtain a compatible original client, install the framework in Manager and import the server owner's profile to receive its selected Mods, shared settings and assets.
Then open `GOnline.exe` as usual: Manager shows update progress, verifies the installation and starts the game.
Updates preserve personal settings. See [installation and updates before launch](docs/owner-updates.md).
Launches remain queued during background checks and support redirected Manager workspaces; outdated running backends are identified explicitly.

**Server owners:** open **0_更新与管理** at the top of the client folder or **SDGO Mod Manager.exe** from the framework package.
The official starter pack is the default; choose DIY to take over configuration, content and compatibility.
[Owner programme packages](docs/owner-programmes.md) and [owner profiles](docs/owner-updates.md) maintain programmes and content separately while players follow one configuration address.
Local-only addons stay on the owner's machine and are never packaged for players.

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
| [Mission AI wingmen](docs/coop-wingmen.md) <!-- catalog: `coop_ai`, `mission_ai` --> | `!ai hard` selects Hard wingmen with the player life allowance; `!ai3 inf` allows unlimited AI respawns |
| [PvE AI TAB roster](docs/pve-ai-scoreboard.md) <!-- catalog: `pve_ai_scoreboard` --> | Automatically shows registered AI teammates in the native PvE TAB roster, including names, units, kills, assists and points while alive or waiting to respawn |
| [Battle AI difficulty](docs/battle-ai.md) <!-- catalog: `battle_ai`, `battle_ai_server` --> | Choose Easy, Medium or Hard PvP AI in the room title. Bots can attempt to escape a fall after a platform breaks |
| [Ace AI pilots](docs/ace-ai.md) <!-- catalog: `ace_ai`, `ace_ai_server` --> | Give PvP AI and friendly mission wingmen a configurable chance to become named Ace pilots with server-authoritative difficulty, HP and ordinary-attack settings |
| [Mission behavior profiles](docs/mission-behavior.md) <!-- catalog: `mission_behavior`, `mission_behavior_server` --> | Choose original OC or current mission AI and spawn behavior, applied together to the client and every Battle channel |
| [Original mission life limits](docs/mission-lives.md) <!-- catalog: `mission_lives` --> | Set a separate life limit for each difficulty of an original mission in Manager |
| [AI pilot dialogue (optional)](docs/ai-dialogue.md) <!-- catalog: `ai_dialogue` --> | AI pilots speak lines and suggest tactics based on the battle and their character; your own DeepSeek key, off by default |
| [Per-round random loadouts](docs/room-random.md) <!-- catalog: `room_random`, `room_random_client` --> | Use `!rand` in the room title to draw each player’s sortie unit or battleship deck from their own hangar every round |
| [Complete PvP All Map](docs/all-maps.md) <!-- catalog: `all_maps` --> | Make the room's All Map choice draw from the complete native PvP map catalog while keeping mission-only maps in missions |
| [Three enhancement systems, one client](docs/over-custom.md) <!-- catalog: `oc_custom_client`, `oc_custom_server`, `oc_custom_battle` --> | Choose OC, G改 1.0 or G改 2.0 per room. Battles apply the selected system’s attributes and preserve the other loadouts. The factory supports OC allocation, challenges and EX abilities. Unit inspection shows the same radar and both sets of parts to owners and visitors. OC item grids include retained success/protection coupons, explicit loading states, smooth page entry and a mouse-accessible EX selector. |
| [Newcomer protection](docs/newcomer-protection.md) <!-- catalog: `newcomer_protection` --> | Server-selected players receive configurable HP and ordinary weapon damage multipliers in missions and PvP; special attacks stay native and the roster stays private |
| [Friend unit gifts (optional)](docs/friend-unit-gift.md) <!-- catalog: `friend_unit_gift_client`, `friend_unit_gift_server` --> | Right-click a friend (online or offline), pick a unit in unit management, and the friend accepts or returns it in Storage. Read-only discovery recovers after transient timeouts. Off until the owner enables it |
| [Unit appearance](docs/unit-appearance.md) <!-- catalog: `unit_appearance_client`, `unit_appearance_server` --> | Up to 20 layered stickers in a tabbed editor with corner wrapping, reversible scratched wear, inventory quotes and configurable consumption, plus explicit RGB mode from the default native paint palette; shared room and battle appearance with cutscene support for units without alternate forms and shutdown-safe decal caches |
| [Collection capsule](docs/collection-capsule.md) <!-- catalog: `collection_capsule` --> | Missing-unit activity machine with configurable price and limits, an owner exclusion list, and encyclopedia acquisition hints that follow the live pool; 15 per week by default |
| [Battle contribution rewards](docs/battle-rewards.md) <!-- catalog: `battle_rewards` --> | Contribution GB/MB, configurable human multipliers and optional per-account gathering rewards |
| [Daily double rewards](docs/daily-rewards.md) <!-- catalog: `daily_rewards` --> | Double battle GB and EXP in a daily window (default 18:00–22:00) |

<a id="long-room-title-commands"></a>

Combine gameplay and AI options in the room title; see [room-title commands](docs/room-commands.md).

## Player assistance and interface

Everyday frame-rate, display, hangar and claim controls.

| Feature | Overview |
|---|---|
| [FPS cap](docs/fps-limit.md) <!-- catalog: `fps_limit` --> | Raise the rendering ceiling while keeping native gameplay speed |
| [Native borderless display](docs/native-display.md) <!-- catalog: `native_display` --> | **Beta** · Native widescreen battles, independent HUD sizing, and locally installed UI artwork |
| [Hangar manager](docs/hangar-manager.md) <!-- catalog: `hangar_manager` --> | Sort the hangar, preview and exchange duplicate units on the unit-management page; results appear at once without a re-login; imported units included |
| [Storage claim all](docs/storage-claim.md) <!-- catalog: `storage_claim` --> | Claim every item or gift in the current storage tab with one confirmation, waiting for native grant and list requests before continuing |
| [Automatic hangar capacity](docs/hangar-capacity.md) <!-- catalog: `hangar_capacity` --> | Raise every account to at least 1200 hangar slots at login (WorldServer) |
| [Chinese shop localization and search](docs/shop-localization.md) <!-- catalog: `shop_localization` --> | Translate names, descriptions and previews with Chinese search; diagnose dictionary and content-text problems in Manager |
| [Chinese sticker names](docs/sticker-localization.md) <!-- catalog: `sticker_localization` --> | Independent localization of reviewed stock sticker names and all exact stock shop labels; authored and unknown names stay unchanged |
| [Chinese native interface text](docs/ui-localization.md) <!-- catalog: `ui_localization` --> | Translate stock Thai/Korean controls, acquisition descriptions and longer system messages; retain simple English and original artwork; custom text stays in content packages |
| [Unit acquisition sources](docs/acquisition-sources.md) <!-- catalog: `acquisition_sources` --> | Combine applied capsule, shop and adjutant sources with blueprint synthesis and acquisition; integrations are optional |
| [Extended room titles](docs/room-titles.md) <!-- catalog: `room_titles`, `room_titles_agent`, `room_titles_server` --> | Enter up to 128 characters in normal, AI, team and mission room creation, settings and rename controls |
| [Login unit showcase](docs/login-showcase.md) <!-- catalog: `login_showcase` --> | Choose which units appear on the login screen: by grade, all, recently registered or a chosen list; SS/SR/SU by default |

## Owner management and content editing

Start with [import routes and content boundaries](docs/content-boundaries.md#choose-the-correct-custom-import-route).
Operator, map, unit/skill, blueprint, shop and capsule guides use fictional examples and distinguish author inputs,
configuration drafts and generated player packages.

Edit and publish server content in SDGO Mod Manager for players to install.

| Feature | Overview |
|---|---|
| [Shop catalog manager](docs/shop-catalog.md) <!-- catalog: `shop_catalog` --> | Five editable defaults, large-catalog paging and search, free identity allocation and shared-record collision protection (WorldServer) |
| [Capsule catalog editor](docs/capsule-catalog.md) <!-- catalog: `capsule_catalog` --> | Includes 35 editable default pools; install paired client/server configuration and manage machines, prices, weights and acquisition routes |
| [Custom sticker import](docs/sticker-import.md) <!-- catalog: `sticker_catalog` --> | Import transparent images, choose first-placement size and apply paired client/server definitions; includes a public editable example |
| [Unit family import](docs/unit-import.md) <!-- catalog: `unit_catalog`, `unit_catalog_server` --> | Import single, two-form, three-stage and directed multi-form packages, generate matching server form graphs, compose [custom skills, icons and paired effect parameters](docs/unit-skill-import.md), and check parameters and weapon callback resources; includes public AR growth and BR armor-purge demo presets |
| [Map and mission import](docs/map-import.md) <!-- catalog: `map_catalog`, `map_catalog_server` --> | Import maps and phased missions in Manager: native party walking movies, unit strips and commander reminders; guardian-protected targets and successful ally retreats; shared player/NPC bounds, native contact hurt and nonlethal HP sync; gate collision, NPC bombardment, ground markings, loading posters and drops, plus native launch pads on battle and mission maps and walkable ground taken from model floors. Authors start with the [PvP map authoring guide](docs/map-pvp-authoring.md). Retain authored names and generate paired client content/server definitions. Includes an OPEN map and eight-phase mission source package with input-file and generated-script views |
| [Operator and ability management](docs/operator-assistant.md) <!-- catalog: `operator_catalog`, `operator_catalog_server` --> | Edit operator appearance, abilities, supply drops and shop drafts in Manager; import shareable packs and publish matching content |
| [AI mech catalog (optional)](docs/ai-catalog.md) <!-- catalog: `ai_catalog` --> | Add the server's sortie-ready units to the AI unit pools |
| [Announcements](docs/announcements.md) <!-- catalog: `announcements` --> | Show a news digest once at login; optional in-game owner notices by time and event |
| [Client resource capacity](docs/client-resource-capacity.md) <!-- catalog: `resource_worker` --> | Configure LAA and use the 64-bit live resource worker for large map packages |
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
| [IME candidates and commit fix](docs/ime-fix.md) <!-- catalog: `ime_fix` --> | Restore Chinese candidates and replace the old preedit range without residual letters |
| [Input method freeze fix](docs/findwindow-fix.md) <!-- catalog: `findwindow_fix` --> | Stop input methods such as iFlytek from freezing or crashing the repack client |
| [Startup crash fix](docs/startup-crash-fix.md) <!-- catalog: `startup_crash_fix` --> | Stop random crashes on the loading screen at game start |
| [Wait-room window initialization guard](docs/waitroom-window-fix.md) <!-- catalog: `waitroom_window_fix` --> | Fix the client sometimes closing right after a room is created |
| [Native data and lifecycle guards](docs/native-data-guard.md) <!-- catalog: `native_data_guard` --> | Wait for initial inventory before page navigation or joining another room, guard missing unit data and beam damage bounds, and retain crash diagnostics |
| [Hangar preview loading guard](docs/hangar-preview-guard.md) <!-- catalog: `hangar_preview_guard` --> | Safely reject failed unit-list and main-hangar GPU loads; retain native thumbnails or the empty-model branch |
| [Special-target selection guard](docs/special-target-guard.md) <!-- catalog: `special_target_guard` --> | Reject an invalid random target count through the existing native failure result |
| [Scene registration lifecycle fix](docs/scene-lifecycle-fix.md) <!-- catalog: `scene_lifecycle_fix` --> | Fix an occasional cleanup crash after a scene object moves to another area |
| [Multiplayer loading synchronization](docs/loading-sync-fix.md) <!-- catalog: `loading_sync_fix` --> | Fix multiplayer starts that occasionally hang on the loading screen (BattleServer) |
| [Native login recovery](docs/login-recovery.md) <!-- catalog: `login_recovery`, `login_recovery_client` --> | When a reconnect after a dropped connection is refused or stalls, clear the old session and retry a limited number of times |
| [Friend list fix](docs/friend-list-fix.md) <!-- catalog: `friend_list_fix`, `friend_list_client_fix` --> | Keep offline friends, current names and ranks with wider pilot-name columns; Chinese actions in the home USER LIST and the built-in messenger |
| [Missing-animation transform input fix](docs/transform-input-fix.md) <!-- catalog: `transform_input_fix` --> | Recover the native transform exit for Apsalus III and verified imported chains with missing transition animations |
| [Battle rank regression fix](docs/rank-progression-fix.md) <!-- catalog: `rank_progression_fix` --> | Stop battle settlement from lowering a pilot's rank (WorldServer) |
| [First login lobby music](docs/lobby-music-fix.md) <!-- catalog: `lobby_music_fix` --> | Restore the lobby music on first login |
| [Activity capsule currency](docs/capsule-currency-fix.md) <!-- catalog: `capsule_currency_fix` --> | Show machine 9301 as 99 coins in the list and purchase confirmation |
| [Shop rental and Unicode labels](docs/shop-labels.md) <!-- catalog: `shop_labels` --> | Readable rental/permanent labels, numeric quantities and Chinese shop options |
| [Chinese shop artwork labels](docs/shop-art-localization.md) <!-- catalog: `shop_art_localization` --> | Translate rank text baked into supported paint artwork |
| [Agent relay log fix](docs/agent-relay-log-fix.md) <!-- catalog: `agent_relay_log_fix` --> | Fix an Agent relay log that reads invalid memory |
| [Agent room-view error forwarding](docs/agent-room-view-error-fix.md) <!-- catalog: `agent_room_view_error_fix` --> | Fix unrelated error pop-ups during room actions (AgentServer) |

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
