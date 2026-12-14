# 原生机体包接口

[返回机体族导入说明](unit-import.zh-CN.md) · [自定义技能导入](unit-skill-import.zh-CN.md) · [机体自定义脚本接口](unit-scripts.zh-CN.md)

任何来源按协议做好的包均可提交导入；接收范围取决于公开内容协议与目标运行时的当前能力，来源拆包和格式转换不属于公开框架。通用工具不附带具体机体、原始记录或模型，服主的草稿、原生截图与发布物保存在各自工作区。

Manager 的 `GET /api/providers/units/api/units` 返回当前接口能力描述（其中 `native_content.native_publication: false` 指单族编辑器的直接确认限制，完整协议包走 `batch_import_supported: true` 的批量应用入口）。

## 四形态通用配方与新增技能入口

- **四形态通用配方**：[`examples/unit-directed-cycle.recipe.json`](examples/unit-directed-cycle.recipe.json) 是 `sdgo.unit-default-presets/1` 作者配方（将 4 条记录连接为 `A → B → C → D → A` 环，仅 `A` 为机库根形态；不含任何私人素材或默认发行业务）。在独立工作区修改 `owner`、`family_key`、全部编号和原版模板摘要后，通过下方的 `preset_recipe.load()` 与 `preset_publication.build(..., recipe=recipe)` 生成 `server-plan.json`、`form-graph-requests.json` 与 `package/`，再走「批量阵容服务端应用（Beta）：整批机体发布包与含新技能机体部署」预检、停服应用并部署客户端，逐形态实测每条边、武器、重生与正常返回。
- **新增技能入口**：完整协议发布物可携带 kind `13` 原生记录、独立技能图集、配套服务端技能行以及引用它的机体定义，通过「批量阵容服务端应用（Beta）：整批机体发布包与含新技能机体部署」写入两端；单族编辑器的缺技能提示不限制完整协议包的批量导入。步骤与完整 JSON 示例见[自定义技能：记录、图标和两端导入](unit-skill-import.zh-CN.md)。

## 机体资料项目与共享素材

`sdgo.unit-project`（默认 `schema_version: 1`，扩展音频/特效闭环包支持 `schema_version: 2`）是独立于玩家运行包的制作项目协议，支持先建立不含机体记录的 `metadata-only` 项目保存资料与海报：

- 根 `project.json` 声明 `project_key`、`name`、`metadata`、`media`、`assets`、制作 definitions、presentation 与完整 `files` SHA-256 清单（`assets/<sha>.png` 携带原图与规范化制作图，不含 DLL、连接凭据、账户或绝对路径）。
- `metadata` 包含 `description`、`short_description`、`gameplay_notes`、`aliases`、`search_examples`、`tags`、`series`、`model_number`、`english_name`、`sources`（`visibility: "private"`）与可选 `declared_unit_id`；可选 `ace_pilot`（`display_name` 最多 48 Unicode 字符 / 64 UTF-16 code unit，`kind` 为 `named` 或 `role`）可在王牌出战时整场替代机体名（可用 `tools/export_unit_ace_pilots.py` 编译为独立的 `owner-pilots.json` 随服主内容交付）。
- `media.activity_poster` 保存原图 `source_sha` 与 `361×322` 派生图 `asset_sha`。
- Manager 接口：`POST /api/providers/units/api/units/projects`（新建）、`GET .../projects`（检索）、`GET .../drafts/<id>/project`（导出项目）、`POST /api/providers/capsules/api/projects/media`（复用至扭蛋目录）。独立活动机草稿按同级同货币原生参考生成价格、频率与陪跑建议（10000 格序列频率，非独立抽样概率）。
- `schema_version: 2` 严格音频/特效闭环校检：提交 `schema_version: 2` 的 `.sdunit.zip` 时，导入端按失败即拒收原则强校验所有 `.mod` 动作 `CFrameEventSys` 帧事件中的 `cmd=11`（`Play3DSound`）音效槽位、`.zsd` 须为 44.1 kHz 单声道非静音 PCM16 WAV，以及武器记录的五项音频/特效资源路径（`@164` / `@224` / `@288` / `@348` / `@1465`），任何资源缺失或格式无效一律拒绝导入；公共辅助接口包括 `owner.units.codec`（`bullet_effect` / `hit_effect` / `hit_sound` / `projectile_model` / `fire_sound` 字段读写）、`owner.units.model_audio_events` 与 `Baseline.record("skill", ...)` 只读技能查询。

## 制作输入与编码校验

RAR/ZIP 提供机体 BIN（4976 字节）、武器 BIN（1871 字节）与 `mdrs`、`anrs`、`txrs`、`fxrs`、`sprs`、`sdrs`、`scp` 等原生资源。主包上限 `32 MiB`，解包上限 `128 MiB`、512 个文件；上传 PNG 上限 `8 MiB`、边长 `1–2048`。所有受保护显示文本按含 NUL 的 UTF-16 单元校验：

| kind | 字段偏移 → 容量（含 NUL） |
|---|---|
| `2` 机体 | `5 → 50`；`105 → 50`；`205 → 50` |
| `10` 武器 | `5 → 50`（`105` 起为数值等数据） |
| `13` 技能 | `5 → 50`；`531`（`0x213`）→ 原生详情首段 `100` 单元（完整说明槽位校验跨度 `300` 单元，含后续子段 `+731`） |
| `34` 物品类别 | `5 → 50` |

### 分片资源制作库（`resource_depot`）

大型素材库可使用 `sdgo:authoring-resource-depot-index/1`，由 `owner.units.resource_depot.ResourceDepot` 读取：固定 SHA-256 的 `index.json`、有序 JSONL 元数据页（每页 `<= 1 MiB`）与 `blobs/<sha256>.bin` 分片（每片 `<= 4096` 文件、`48 MiB` 原始 / `64 MiB` 压缩，最多缓存 4 页元数据与 2 个分片）。该接口仅供开发读数，不写入游戏目录或安装运行包。

### 特效纹理的资源域准备

`owner.units.effect_resources` 提供独立制作辅助接口：
- `texture_carriers` 按 ZFX v1–v5 布局读取 emitter 的 32 字节纹理字段（至首个 NUL 结束）；并支持精确的 `native-final-emitter-subdivision-eof-v1` 短文件边界（v5、无网格 emitter、最后一个 type 1 emitter 恰好在 subdivision 数量字段前结束时保留原短文件并标明默认零值）。
- `scope_textures(owner, effects, read_texture, destination_read)` 为特效及关联 TXR 生成服主资源域路径并同步改写字段（支持 PNG、DDS、TGA、JPEG，保留原字节；输入叶名可含 `+`，输出须为安全命名空间路径且不覆盖目标已有不同字节）。ZFX 的模型依赖需另由模型资源域适配。

### 初始化脚本制作声明

制作项目可通过 `native_programs`（`{manifest_path, manifest_sha256}`）携带 Lua 5.0 编译脚本声明与 `.scp` 成员（单族编辑器确认仍拒收带新增脚本的项目；完整协议发布物通过 `compile_bundle` 输出绑定最终目录 SHA-256、程序摘要与武器字节的 `SDGOPR1` sidecar）。

声明 schema 为 `sdgo.unit-native-programs/1`（v2 见 [schema](unit-native-programs-v2.schema.json)）：
- 必填：`owner`、`revision`、`vm_abi="lua50-x86-double64"`、`phase="after-original-root-loader"`、`root_profile="closure-publications-only-v1"`。
- `programs`：每项含 `resource`、项目内 `member`、`sha256` 与完整 `exports`（根代码只能导出不捕获外部局部变量的函数）。
- `weapon_initializers`（v1）或 `weapon_callbacks`（v2）：每项含 `weapon_id`、1871 字节源武器 `weapon_sha256`、`export` 与 `role`——`ranged`（`+1569`）、`special_ranged`（`+1669`）、`initializer`（`+1771`），均严格校验 100 字节 UTF-16 函数名字段（v2 `SDGOPR1` 头写入角色码）。
- **脚本内资源闭包**：`owner.units.native_programs.literal_resource_references(program_bytes)` 提取 Lua 5.0 常量中的完整资源路径（排除调试文件名），`validate_resource_dependencies(...)` 在批量预检与应用时从实际归档／兼容原版核对字节摘要，缺资源或摘要不符在写 SQL 前拒绝。完整测试步骤见[特殊武器与变形后的攻击](unit-skill-import.zh-CN.md#特殊武器与变形后的攻击)。

### 技能与浮游记录 profile

制作项目可用 `native_content` 引用 [`sdgo.unit-native-content/1`](unit-native-content.schema.json) 清单组织完整原生记录与资源，已知布局包括 kind `11`（732 字节）、kind `12`（1559 字节，`native-type12-1559-v1`）、kind `13`（1132 字节）与 kind `79`（89 字节，`native-type79-89-v1`）。kind 13 偏移 `+284` 的小端 `u32` 非零时，完整发布物或配套客户端必须提供对应的 kind 79 记录。

- **服务端定义编辑与模型摘要**：`POST /api/providers/units/api/units/drafts/<id>/native-server-definition` 支持 `template`、`explicit` 或草稿 `draft`（仅 `template`/`explicit` 可发布）；发布编译器会根据最终发布的模型字节重算机体记录 `+672` 处的 64 字节 UTF-16 模型 MD5 摘要（`owner.units.model_integrity.rebind_model_digest`）。
- **服务端依赖、图集与身份**：
  - 技能使用 [`sdgo.unit-server-dependencies/1`](unit-server-dependencies.schema.json)，浮游使用 [`sdgo.unit-server-funnels/1`](unit-server-funnels.schema.json)（与 732 字节记录逐值对应），由 `owner.units.server_dependencies.apply` 在目录事务内写入（`pending_skill_ids` / `pending_funnel_ids` 仅限制单族确认，批量应用会核对完整声明并放行自有技能）。
  - 技能图集使用 [`sdgo.unit-skill-atlases/1`](unit-skill-atlases.schema.json)，`owner.units.skill_atlases` 编译为 `SDGOAT1` v1 `skill-atlases.bin`。
  - 固定编号分支专项适配使用 [`sdgo.unit-skill-identities/1`](unit-skill-identities.schema.json) 与[原生技能身份选择器](skill-identity.md)（非全局白名单或必选步骤）。
- **记录校验与换号 profile**：`owner.units.profiles.skill_target_1132` 校验 `882 → 1132` 字节投影（插入 `[105,155)` 与 `[931,1131)` 零区，末字节保留在 `1131`，分支域 `0..3`），`validate_relocated_record`（`sdgo.native-type13-relocated-record/1`）仅允许改写首 4 字节及可选的偏移 `304 → 354` 关联技能编号；`funnel_target_732` 校验 732 字节记录且仅允许改写首 32 位编号。

## 服务端 definitions JSON 与有向形态图

补充定义接口使用 `schema_version: 1`：
- `root_unit_id`：进入机库的根形态（仅根形态设 `SallyReady=1`，其余为 `0`）。
- `behavior_profile`：`native-single-form-v1`、`native-linked-forms-v1`、`native-one-way-forms-v1`、`native-entry-forms-v1`、`native-self-transform-v1`、`native-three-stage-forms-v1`、`native-directed-forms-v1`（2–64 条闭合、弱连通完整记录）。
- `item_template_id` 与可选 `item_text`（`{"description", "usage"}`，写入 kind 34 `+0xD6` 与 `+0x19E`，各限 99 个 UTF-16 单元，不沿用模板文字）。
- `units`、`weapons`：完整字段以 `owner/units/model.py` (`schema()` / `field_value()`) 与 `owner/units/repository.py` 为准；结构示例见 [minimal draft](examples/unit-family.example.draft.json)。

```json
{
  "schema_version": 1,
  "root_unit_id": 29001,
  "behavior_profile": "native-directed-forms-v1",
  "units": [
    {"UnitNumber": 29001, "UnitNumber_Transform": 29002},
    {"UnitNumber": 29002, "UnitNumber_Transform": 29003},
    {"UnitNumber": 29003, "UnitNumber_Transform": 29002},
    {"UnitNumber": 29004, "UnitNumber_Transform": 29002}
  ]
}
```

变形目标必须与完整客户端记录 `+316` 一致（`sdgo.unit-transform-graph/1`）。有向多形态发布时，`服务端计划` 输出 `server-plan.json`、`form-graph-requests.json`（`sdgo.unit-roster-form-graphs/1` / [`sdgo.unit-form-graphs/1`](unit-form-graphs.schema.json)，条件路由支持 `form_routes` 声明武器/计时/事件触发形态转换）与同版客户端目录；批量控制器在停服后核对 SQL、所有权与 `tbl_UnitGradeInfo`，生成 `SDGOUF1`/`SDGOUF2` 与宿主授权 `SDGOUA2`（160 字节头 + 图 + `u32 ID + 114 字节` 战斗定义，末尾 `0x6A` 为 `UserGradeLimit`、`0x6E` 为 `LevelRating`），写入每台 BattleServer 的 `unit_catalog_server`（并要求 `transform_input_fix` 的 `unit.transform_recovery/1` 与 DLL 导出 `SdgoUnitDirectedFormsCapabilityV1`）。

### 数据驱动战斗机制与沙盒 Lua 脚本边车

- **战斗机制边车（`combat-mechanics.bin` / `unit-combat-mechanics-authority.bin`，`SDGM` v2）**：由 `owner.units.combat_mechanics` 编译，支持蓄力替换武器（含骨骼挂点 `CEffect` 特效、`CSoundSystem` 蓄力/就绪音效与蓄力光抗/护盾穿透，灵感参考 [孤独的厨二](https://space.bilibili.com/17327084)）、浮游齐射上限、抗光束披风减伤、耐久阈值锁定变形以及技能触发武器倍率等数据驱动规则，客户端与对战服独立校验加载。
- **沙盒 Lua 5.4 自定义脚本（`unit-scripts.bin` / `unit-scripts-authority.bin`，`SDGS` v1）**：由 `owner.units.unit_scripts` 编译，按机体编号绑定受内存（2 MiB）与指令预算（50,000）约束的自定义战斗回调，详细字段、回调与上下文 API 见[机体自定义脚本接口](unit-scripts.zh-CN.md)与中性示例 [`examples/unit-script.example.lua`](examples/unit-script.example.lua)。

### 原生模型路径与错误码

- **替代模型（`+738`）**：主模型位于 `+612`，可选替代模型位于 `+738`（均为含 NUL 30 UTF-16 单元；仅接受空值或 `mdrs/*.mod` 完整资源路径）。
- **错误定位**：`unsupported_forms`（核对 profile 与闭合形态数）、`id_native`（全局跨 kind 编号冲突，机体须在 `10001..30000` 并通过 `owner.units.relocation.plan` 重编）、`weapon`（补齐 kind 10/1871 字节记录及脚本/浮游/特效）、`field_invalid`（按 SQL 列类型与上下界修正）。

## 公开预设配方与自动阶段规则

[`mods/unit_catalog/default-presets.json`](../mods/unit_catalog/default-presets.json) 使用 `sdgo.unit-default-presets/1`（配方用 `profile`，生成的定义用 `behavior_profile`）：

- 开发者入口：[`preset_recipe.load(path)`](../owner/units/preset_recipe.py) 与 [`preset_publication.build(output, baseline, repository, module_binary, recipe=recipe)`](../owner/units/preset_publication.py)（不写 SQL 或安装客户端；输出交由 Manager [批量阵容服务端应用（Beta）：整批机体发布包与含新技能机体部署](unit-import.zh-CN.md#把批量阵容应用到服务端)）。
- 自动阶段规则 `stage_rules`（阈值 `1–99` 整数，对应起点技能 1/2 且 `Activate=2`、`ActivateValue` 一致，通过 [`stages.encode(rules, catalog, records)`](../owner/units/stages.py) 编译为绑定目录摘要的 `stage-rules.bin`）：

```json
[
  {"unit_id": 29001, "target_unit_id": 29002, "skill_id": 74001, "max_hp_percent": 85},
  {"unit_id": 29002, "target_unit_id": 29003, "skill_id": 74002, "max_hp_percent": 45}
]
```

## 客户端内容、设计图展示与扩展接口

- **设计图制作声明（`blueprints`，每族最多 16 份）**：含 `id`、`enabled`、`name`、`output_unit_id`、`source`、`recipe_template_id`、`item_template_id`、可选 `recipe_sprite`（<=29 ASCII）、`item_category_id`、`materials`（3–5 个 `{unit_id, minimum_level}`，首项为关键机体）、`minimum_player_level`、`repay_point`、`internal_name`、`encyclopedia_primary`，以及可选 `client_templates`（`sdgo.unit-blueprint-client-templates/2` 须提供完整 kind 33/1197 字节配方记录、kind 34/614 字节物品记录与 `resource_dependencies` TXR 闭包；单纹理 <=16,777,216 像素，闭包 <=67,108,864 像素 / 128 资源 / 128 MiB；见 `owner/units/blueprints.py` 与 `blueprint_codec.py`）。
- **客户端目录与归档分段**：`SDGOUN1` 最多 8,192 条记录、64 MiB 负载（机体 `2`、武器 `10`、物品 `0x22`、图鉴 `0x55` 614 字节按连续 global ID 枚举，商城列表读取 `0x55 +14` 的 122×122 图标，机体三处图片消费者分别为 `4654`/`4754`/`4854`）。`resource-overlay.ini`（schema 1，上限 2 GiB / 单文件 64 MiB）支持拆成 `2–32` 段（`parts=N`、`part_chunks=C`，`resources.zpk` 与 `resources.<k>.zpk`，全局块号 `[k*C, (k+1)*C)`，整流 `archive_sha256` 一致），并通过 `SdgoGetResourceOverlayBrokerV1` 与扭蛋目录共用资源代理。
- **按类型重编号**：`owner.units.relocation.plan`（`sdgo:record-relocation-request/2`）支持 `allocation.kindPolicies` 与 `target_domains`，将机体约束在 `10001..30000` 全局未占用号段内；重编号后须同步刷新所有派生引用与资源。
- **批量包与获取预览**：`GET /api/providers/units/api/units/acquisition` 返回只读获取建议；完整批量包（`server-plan.json`、`form-graph-requests.json`、`package/`）可通过 Manager 或 Python `owner.units.batch_server.{preflight,apply,readback}` 应用，活动制作数据归属扭蛋目录配置（`project_assets`、`activity_drafts`、`activity_machines`、`activity_preferences`）。
