# Framework, owner content and local state

[简体中文](content-boundaries.zh-CN.md) · [Back to the feature index](../README.md) · [Manager](mod-manager.md) · [Owner publication](owner-updates.md)

## Design principles

Manager keeps the generic framework, custom owner content, server database definitions, and private player/runtime data strictly separated so owners can publish updates safely without distributing original game files or server secrets.

| Ownership | Contents | Distribution |
| --- | --- | --- |
| Framework | Manager, core, Mod programs, interfaces, generic defaults, configuration contracts, and SQL templates | Framework source and official Stable/Beta channels |
| Owner programmes | Explicitly owner-distributable compiled client patches and their official baseline lock | Separate owner programme endpoint; source stays private; local-only Mods stay excluded |
| Owner shared content | Mod selection/version lock, shared settings, added units, models, textures, and generated catalogs | Owner-selected private Git, HTTPS, or offline directory/package |
| Owner server definitions | Concrete unit, shop, sticker, and reward records and generated server apply plans | Server maintenance workflow, never executed by a player profile |
| Private/runtime data | Credentials, tokens, birthday rosters, real accounts, inventory, currency, databases, logs, and recovery state | Local/server private workspace only, never distributed to players |
| Original base and complete backup | Original programs/archives or an optional assembled snapshot | Obtained separately; optional backup only |

A private distribution endpoint still never carries credentials or player databases. The owner's editing workspace and its player-shareable subset remain separate.

## Choose the correct custom-import route

Identify custom files by their root manifest or format rather than just the `.zip` extension—author inputs, editable drafts, and generated player packages have different entry points in Manager:

| Input | Identification and Manager route | Remaining work |
|---|---|---|
| Raw unit RAR/ZIP or `sdgo.unit-project` | **`服主工具`** -> **`机体导入`** ([Unit Import](unit-import.md)) | Complete definitions and previews; new skills use the [paired skill example](unit-skill-import.md). |
| Compiled unit `publication/` | `server-plan.json` plus `package/`; **`机体导入`** batch roster apply | Server preflight/maintenance/apply/readback and matching client installation. |
| `.opack` | `operator-pack.json` (`sdgo.operator-pack`); **`服主工具`** -> **`副官与能力`** ([operator pack preview](operator-pack-protocol.md#assemble-a-neutral-sharing-package)) | Save draft first; server, client, ability activation, and optional shop steps remain separate. |
| Map authoring folder | `map.json` (`sdgo.map-package`); **`服主工具`** -> **`地图与任务导入`** ([Map Import](map-import.md#a-minimal-example-without-existing-map-artwork)) | Register, compile, install client, and check/apply server. |
| Capsule semantic JSON | `units`, `fixed_machines`, `custom_machines`; **`服主工具`** -> **`扭蛋机`** ([capsule editor](capsule-catalog.md#example-a-fictional-training-pool-and-configuration-exchange)) | Retain source identity/policy, compile, and apply both sides. |
| Shop JSON / author example ZIP | `catalog_id`, `products`; unzip a [typed example](../examples/shop/README.md) and import `shop.json` in **`服主工具`** -> **`商城商品`** | Import draft in the same workspace, then explicitly list and apply. |
| Custom sticker image or `sdgo.owner-stickers/1` | Transparent raster/SVG or `manifest.json` + `images/<id>.png`; **`服主工具`** -> **`自定义贴纸`** ([Custom sticker import](sticker-import.md)) | Set first-placement size, run preflight, install to client, and apply server definition to stopped WorldServer. |
| AI grouping rules | `exclude`, `levels`, `templates`; **`服主工具`** -> **`AI 机体清单`** ([AI Catalog](ai-catalog.md)) | Check current catalogs, generate, and install matching version on both sides. |
| Mission `profile.bin` | **`服主工具`** -> **`任务行为`** ([Mission Behavior](mission-behavior.md)) | Validate the full client/Battle group, apply paired files, and restart. |
| `server-profile.json` / `profile-source.json` | **`更新`** -> **`玩家联机同步：安装并跟随服主配置`** ([Owner profile/content update](owner-updates.md#example-deliver-fictional-training-content-offline)) | Player resolves locks/downloads/hashes before installation; no server SQL execution. |
| Generated player runtime ZIP | **`游戏功能`** (select client) -> **`导入功能扩展包`** (Import Feature Pack) | Manifest/dependency/ownership checks. Do not rename raw author `.opack`, map folders, shop JSON, or `SDGO-player-connection.zip` to use here. |

FRP endpoints use **`服主工具`** -> **`FRP 配置与分发`** ([FRP connectivity](frp-distribution.md)). Posters, portraits, and audio use each authoring tool's own asset inputs. A single image, rule, or native record does not implicitly create its referenced unit, offer, mission, or database definition.

For example, an author chain imports a fictional Training Unit and its skill first, reads back paired definitions, explicitly adds it to a Training Pool or creates an unlisted shop offer, separately imports a self-authored Training Operator, and publishes the shared content and version locks—keeping stable IDs across steps using your own authored assets.

## SQL ownership

Generic framework SQL defines tables, procedures, triggers, or parameterized maintenance queries for the selected server; it is implementation code, not a dump of any server's records.

Concrete `INSERT`/`UPDATE` plans generated from owner unit, shop, sticker, or reward edits are owner server definitions and always require server preview, maintenance windows, and transaction checks. Importing a player profile never executes SQL or migrates databases, and real account, inventory, and currency records never leave the server as definition exports.

## Sources and installation

An owner profile records base-client compatibility, an exact framework version/digest, selected Mods, shared settings, and content hashes across Git, HTTPS, and offline transports. Personal login, display/FPS settings, and explicitly local preferences remain on the player's machine, while source, digest, or dependency failures preserve the existing installation. An optional complete-client snapshot can be assembled from the same lockfile as a backup copy rather than acting as a separate configuration source.

## Technical details

- **Framework SQL registry:** `distribution/artifact-ownership.json` declares every framework SQL template. For example, a generic collection initialization query builds a local index from a server's existing inventory; the query template is distributable framework code, while its resulting account, unlock, and inventory rows stay local.
- **Generic `owner/` modules:** Source files under `owner/` implement generic owner tools in Manager and never store private records or server-specific rows.
- **Profile layering:** Official and owner programme identities, DLLs, and interface declarations belong to their respective programme sources, while the content layer modifies only declared settings and assets.
