# Unit family import

[简体中文](unit-import.zh-CN.md) · [Back to the feature index](../README.md)

![Unit import: parse an authoring package, save a draft and review generated icons](unit-import-demo.webp)

Use the **`机体导入`** (Unit import) panel in SDGO Mod Manager to parse unit archives (`.rar`, `.zip`, `.sdunit.zip`), fill in missing server definitions, review generated shop and capsule icons, write unit definitions to the server, and export a client package for players.

The **`机体导入`** panel runs only inside Manager; the game never loads it. Both runtime Mods (`unit_catalog` on the client and `unit_catalog_server` on BattleServer) ship disabled until matching content is installed. Packages prepared from any source are accepted through the documented protocols; source extraction and format conversion remain outside the public framework.

| Component | Runs on | Role |
| --- | --- | --- |
| Manager **`机体导入`** (Unit import) panel | Owner PC | Parse archives, complete definitions, generate icons, confirm, and publish |
| `unit_catalog` | Client | Registers imported unit, weapon, skill, item, and resource overlays |
| `unit_catalog_server` | BattleServer | Enforces multi-form graphs and binds imported unit skills |

## Default demo presets included with the Mod

![Kindling Inheritor: three excerpts of native GM, Gundam and decisive-equipment combat](unit-default-growth-demo.webp)

Manager enables **`自动登记默认演示预设`** (Auto-register default demo presets) by default, registering two public authoring demos once a compatible client and `WorldServer` are configured, the server group is stopped, and matching programmes are installed (Manager never stops or restarts game services):

| Demo | Design |
| --- | --- |
| **薪火计划·继承者** (Kindling Inheritor) | Four-point `AR` three-stage growth unit (`GM → Gundam → ν Gundam` appearance, `14,000` HP across stages): upgrades at `<= 85%` HP with its tactical skill and `<= 45%` HP with its decisive skill (no HP heal). Standard equipment persists across respawns in that match; decisive equipment must re-trigger, and a new match starts from GM. |
| **余烬装甲试验机** (Ember Armor Testbed) | Three-point `BR` one-way armor purge (`Armored Alex → Unarmored Alex`): purges at `<= 60%` HP with its purge skill, trading armor for mobility and rifle pressure without healing. |

Models, animations, and original textures come from your own compatible client (`unit_catalog/presets`). Registration only installs definitions and display assets—it never grants units, creates shop products, or adds gacha slots. Turning **`自动登记默认演示预设`** off keeps already-installed data.

Both recipes live in [`mods/unit_catalog/default-presets.json`](../mods/unit_catalog/default-presets.json); see also the [four-form cyclic recipe](examples/unit-directed-cycle.recipe.json) and the [protocol guide](unit-import-protocol.zh-CN.md#公开预设配方与自动阶段规则).

## Workspace setup

Open `SDGO Mod Manager.exe`, select **`机体导入`** (Unit import) in the sidebar, expand the top **`第一步：设置配置文件与游戏／服务器路径`** (Step 1: Set config file & game/server paths) / **`工作目录与配置文件路径（点此修改）`** (Working dir & config file paths — click to edit) card, and configure:

- **`机体制作工作区（可沿用已有目录）`** (Unit authoring workspace): Select an existing folder with `unit-families.json` to keep its drafts, IDs, and history, or leave empty to use `data/units`.
- **`配套客户端目录`** (Matching client folder): The compatible client matching your server.
- **`WorldServer INI（留空只生成离线发布物）`** (WorldServer INI): Leave empty for offline authoring only (reads local database settings; credentials never enter player packages).
- *(Developer fields)*: Open **`开发者选项`** (Developer Options) in the bottom-left sidebar to reveal **`原生定义快照目录`** (`snapshot`), **`机体客户端 DLL（用于导出）`** (`module_binary`), and **`7-Zip 程序（可选）`** (`archive_executable`, used for `.rar` extraction).

Click **`保存位置设置`** (Save locations).

## Single-unit RAR/ZIP import workflow

1. **Parse an archive**: Drag and drop a `.rar`, `.zip`, or `.sdunit.zip` into the upload zone or click **`选择文件并解析`** (Select file & parse). IDs and fields are read from the internal BIN records, not filenames. (`sdgo.unit-project` `schema_version: 2` `.sdunit.zip` packages also run strict fail-closed validation of `.mod` `Play3DSound` frame events, 44.1 kHz mono non-silent PCM16 `.zsd` audio, and all five weapon audio/effect fields.)
2. **Choose root form & profile**: Single-form units (`0` target) are detected automatically; multi-form units let you pick **`机库根形态 *`** (Hangar root form) and **`形态与变形方式`** (Forms & transform mode).
3. **Fill definitions & item text**: Decoded stats stay read-only; fill empty server fields manually, upload a typed JSON (**`补充服务端定义`**), or pick a stock template (templates fill empty fields only). Pick **`物品类目参考模板`** (Item category reference template) and fill **`性能说明`** (Description) and **`使用说明`** (Usage, up to 99 chars each; template text from another unit is never reused).
4. **Resolve dependencies**: Review **`缺失项与校验问题`** and upload missing models, animations, textures, effects, SPRs, or weapon/skill files under **`补充依赖文件`**. (If a skill in slot 1 or 2 is missing and you intentionally choose to drop it, use **`移除缺失技能 … 后导入`**; for adding new skills without removing them, use the batch route in [custom skill import](unit-skill-import.md).)
5. **Preview in game (optional)**: Click **`保存草稿`** (Save draft), then **`准备测试预览环境`** (Prepare test preview environment) -> **`启动测试客户端试看`** (Launch test client preview) to inspect the unit in the game's shop unit view and capsule preview without touching the server (**`读取测试客户端试看结果`** (Read test-client preview result) / **`清理过期预览文件`** (Clean up expired preview files)).
6. **Confirm icons & import**: Select or upload shop and capsule PNGs (`<= 8 MiB`, `1–2048` px), switch to **`由所选源图生成对应尺寸`** (Generate target dimensions from selected source image) if replacing borrowed stock artwork, tick **`我已核对本版本生成的商城图标。`** and **`我已核对本版本生成的扭蛋图标。`**, click **`保存草稿`**, and click **`确认并导入`** (Confirm and import).

- **With `WorldServer INI`**: Writes unit, weapon, name, and item-category definitions in one SQL transaction (refresh native service caches as prompted; multi-form graphs apply through the batch controller).
- **Offline**: Updates the workspace catalog and enables **`下载服务端计划`** (Download server plan, owner-only server ZIP) and **`下载玩家客户端包`** (Download player client package, player client ZIP).

## Multi-form profiles & applying a batch roster to the server

Single, two-form, three-stage, and general directed families share one protocol:

| Design | `behavior_profile` | Complete records & transform targets |
| --- | --- | --- |
| Single form | `native-single-form-v1` | `A → 0` |
| Reciprocal two-form | `native-linked-forms-v1` | `A → B`, `B → A` |
| One-way two-form / purge | `native-one-way-forms-v1` | `A → B`, `B → 0` (see Ember) |
| Self-referencing | `native-self-transform-v1` | `A → A` |
| Entry into reciprocal pair | `native-entry-forms-v1` | Entry `E → A` into published `A ↔ B` (requires form graph on server) |
| Three-stage growth | `native-three-stage-forms-v1` | `A → B`, `B → C`, `C → 0` (see Kindling) |
| Directed multi-form | `native-directed-forms-v1` | `2–64` complete closed records in one weakly connected family |

Conditional routes can be saved in a directed family's authoring project. With a selected inventory root, `form_routes` lists each source form, destination and event. Compiled unit publications seal `form-graphs.bin`, paired combat-mechanic rules (`combat-mechanics.bin` `SDGM` v2: charged replacement weapons with bone-mounted `.zfx` charge/ready visuals, `CSoundSystem` charge/ready audio, and charged beam/shield pierce, funnel volley limits, beam mantle mitigation, HP form locks, and skill weapon scale modifiers — charge visual/audio & beam-pierce integration inspired by [孤独的厨二](https://space.bilibili.com/17327084)), and optional [sandboxed Lua custom unit scripts](unit-scripts.md) (`unit-scripts.bin` / `unit-scripts-authority.bin`), enforced against `unit_catalog_server` authority on BattleServer. During native respawn after a conditional swap, orphaned bone effects are unlinked and the original sortie deck pair is restored.

## Applying a batch roster to the server

Complete protocol publications (including single-family packages with new skills, or multi-family rosters) contain `server-plan.json`, `form-graph-requests.json`, and `package/`:

1. Set **`WorldServer INI`** in **`机体导入`**. The roster applies to that `WorldServer` and its sibling `BattleServer`, `AgentServer`, and `StoreServer` folders.
2. Under **`批量阵容服务端应用（Beta）：整批机体发布包与含新技能机体部署`** (Batch roster server apply (Beta): full unit release packages & new-skill deployments), pick the publication folder (**`选择目录…`**) and click **`1. 写入前检查`** (Pre-write check). It inspects without writing: family counts, shared skill/funnel/affiliation diffs, BattleServer `unit_catalog_server` readiness, running services, and any refused families.
3. **Stop every native service in the group yourself** (Manager never stops or starts game processes).
4. Click **`2. 写入服务端（需先停服）`** (Write to server, stop server first) and confirm the change review dialog. Manager writes shared skills/funnels/affiliations, applies each family in dependency order, compiles `form-graphs.bin` and `unit-form-authority.bin` onto each BattleServer, and enables `unit_catalog_server`.
5. Click **`3. 核对服务端数据`** (Verify server data) to confirm alignment, then restart the server group and distribute the player client package from **`下载玩家客户端包`** (`SDGO-UnitImport-Client.zip` / `Install-UnitCatalog.ps1 -ClientRoot D:/Games/SDGO`).

Batch apply automatically registers the publication for shop/capsule use; if applied externally, click **`登记给扭蛋机和商城`** (Register for capsules and shop).

## Making units obtainable & distributing to players

Confirming an import **never grants units, lists shop offers, or adds gacha slots** automatically:

- **Shop**: Open **`商城商品`** for the same database, click **`刷新物品目录`**, select the unit's item category, create an offer, set price/validity, save, and **`应用到游戏`**.
- **Fixed / custom capsules**: In **`机体导入`**, click **`同步已确认机体与扭蛋头像`** (Sync confirmed units & portraits), then configure slots, prices, and weights in **`扭蛋机`**, compile, and apply. (Imported C/B/A roots can enter custom ordinary slots; S-rank candidates follow SR/SS rules.)
- **Dedicated activity machines**: Open **`扭蛋机`** -> **`独立活动扭蛋机`** -> **`批量阵容的 S 级机体`** to draft activity pools and swap `361×322` posters (**`更换活动海报`** / **`上传正式海报`**).
- **Blueprints & Ace pilots**: Blueprint recipes (3–5 materials) and optional `metadata.ace_pilot` overrides can be authored in unit projects; see [collection capsule](collection-capsule.md) and [unit acquisition sources](acquisition-sources.md) for encyclopedia integration, and [custom skill import](unit-skill-import.md) for adding new kind-13 skills and weapon callbacks.
- **Player distribution**: Close the game and import the ZIP from **`下载玩家客户端包`** in Manager's **`游戏功能` → `导入功能扩展包`** (Import Feature Pack), or run `powershell -NoProfile -ExecutionPolicy Bypass -File Install-UnitCatalog.ps1 -ClientRoot D:/Games/SDGO` (`-Uninstall` to remove). Keep workspace backups of drafts, IDs, and receipts.

## Technical details

### Troubleshooting & error codes

| Log / Error code | Meaning & fix |
| --- | --- |
| `native unit catalog registered: ...` | Imported units loaded cleanly in `sdgo/logs/sdgo.log`. |
| `unit <id> weapon <id> is unavailable` | Client package mismatches server data (missing weapon, form, or item). |
| `native allocation failed` / `insertion failed` | Native registration aborted to prevent partial load. |
| `unsupported_forms` | Profile mismatch (e.g., two-form requires 2 records; three-stage requires 3 linear records; use `native-directed-forms-v1` for general closed graphs). |
| `id_native` | Global Grid ID collision across kinds (unit IDs must also stay in `10001..30000`; relocate via `owner.units.relocation.plan`). |
| `weapon` | Supply both the kind-10 (1871-byte) client record and server definition plus scripts/funnels/effects. |
| `field_invalid` | Respect SQL column types/bounds (`UserGradeLimit` is SQL `int`, `SallyReady` is a byte). |

### Limits, binary layout, and GameTest captures

- **Client Mod settings (`游戏功能` -> `机体导入` -> `设置`)**: **`机体目录功能`** (`Enabled`, default on) and **`有向多形态模型链（需服务端形态图授权）`** (`FormChains`, default on, requires `transform_input_fix` `>= 1.1.0` when multi-form chains are enabled).
- **Archive & catalog limits**: Source archives `<= 32 MiB` (`128 MiB` / `512` files unpacked). Installed `SDGOUN1` catalogs allow up to `8,192` records and `64 MiB` payload across all publishers; resource overlays (`resource-overlay.ini`, `resources.zdx`, `resources.zpk`, split into `resources.<k>.zpk` parts when large) share `SdgoGetResourceOverlayBrokerV1` with the capsule catalog.
- **Text & encoding**: Native SQL `varchar` internal names must be ASCII; Chinese display names write to client UTF-16 records and `tbl_UnitNames.NameCN` (checked via readback; UTF-16 NUL limits: `50` units at `+5`/`+105`/`+205` for units/weapons/items, `50` at `+5` and `100` for the primary visible description at `+531` within the `300`-unit validated description span for skills, `100` at `+0xD6`/`+0x19E` for kind-34 `性能`/`使用`).
- **Blueprint templates, form-graph authority & scripts**: Full record formats, `sdgo.unit-blueprint-client-templates/2`, `SDGOUA2` battle-definition authority, `SDGOPR1` scripts, `owner.units.effect_resources`, and `owner.units.batch_server` Python APIs are documented in [unit-import-protocol.zh-CN.md](unit-import-protocol.zh-CN.md).
- **GameTest checks & portrait captures**: Run `tools/game_test.py` against isolated test environments (`UnitPresentations=1`, `CaptureNativeFrames=1`, `UnitPortraits=1` with `python -m tools.game_test_portraits --run-dir build/game-test-runs/unit-check --unit <root-unit-id> --output build/native-unit-portraits/new-unit`; see [native testing guide](game-test.md)).

## One-time PvP unit rewards

Content authors can append a `0x33` quest record to the unit catalog. The client checks the quest ID, text, PvP conditions and reward references before registration. The item must refer to a registered unit. Existing IDs are never replaced.

The owner deploys the matching server definition separately. A client record alone cannot advance progress or grant a unit. The server uses the native claim flow by default. Owners may enable [gift mail](quest-gifts.md) for selected quests.

> The PvP unit unlock workflow was inspired by community creator **[孤独的厨二](https://space.bilibili.com/17327084)** and reimplemented independently through native catalog registration.
