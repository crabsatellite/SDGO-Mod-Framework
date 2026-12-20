# 机体族导入

[English](unit-import.md) · [返回功能目录](../README.zh-CN.md)

![机体导入：解析制作包、保存草稿并核对生成图标](unit-import-demo.webp)

在 SDGO Mod Manager 的**「机体导入」**面板中导入机体包（`.rar`、`.zip`、`.sdunit.zip`），补齐缺少的服务端定义，预览并确认商城／扭蛋图标，把定义写入服务端，并导出给玩家安装的客户端包。

「机体导入」面板只在 Manager 内运行，游戏不会加载它。客户端 `unit_catalog` 与 BattleServer `unit_catalog_server` 均在安装对应内容后才会启用。任何来源按协议做好的包均可提交导入；来源拆包和格式转换不属于公开框架。

| 组成 | 运行在 | 负责 |
|---|---|---|
| Manager「机体导入」面板 | 服主电脑 | 解析、补齐、出图、确认与发布 |
| `unit_catalog` | 客户端 | 加载导入机体的原生记录、图标与模型资源归档 |
| `unit_catalog_server` | 对战服务器 | 校验有向形态图并绑定导入机体的技能 |

## 随 Mod 提供的默认演示预设

![薪火计划·继承者：吉姆、高达与决战装备的三段原生实战摘录](unit-default-growth-demo.webp)

Manager 默认开启**「自动登记默认演示预设」**。当服主配置好兼容原版客户端与 `WorldServer`、服务组处于停止状态且配套程序齐全时，Manager 会自动登记两台公开演示机（Manager 不会替你停止或重启游戏服务）：

| 演示机 | 原生素材与战斗设计 |
|---|---|
| **薪火计划·继承者** | 4 点 `AR` 三阶段成长机（吉姆 → 高达 → ν 高达外观，全阶段统一 14,000 耐久）：耐久 `<= 85%` 且战术接续技能生效时首次升级，`<= 45%` 且决战授权技能生效时进入决战换装，均不恢复耐久；本局重生保留标准换装，决战换装需重新触发，下局从吉姆重新开始。 |
| **余烬装甲试验机** | 3 点 `BR` 单向爆甲机（装甲阿历克斯 → 脱甲阿历克斯）：耐久 `<= 60%` 且破壳技能生效时单向爆甲，以装甲换取机动与步枪压制，不恢复耐久。 |

模型、动作与原版贴图均从服主的兼容客户端复用（生成于 `unit_catalog/presets`）。预设只登记定义和展示资源，不发放库存机体，也不上架商城或放入扭蛋槽位；关闭「自动登记默认演示预设」会保留已经安装的数据。

两台预设的公开配方位于 [`mods/unit_catalog/default-presets.json`](../mods/unit_catalog/default-presets.json)；另可参考[四形态有向环通用配方](examples/unit-directed-cycle.recipe.json)与[协议说明](unit-import-protocol.zh-CN.md#公开预设配方与自动阶段规则)。

## 准备与工作区设置

打开 `SDGO Mod Manager.exe`，在左侧选择**「机体导入」**，展开顶部「第一步：设置配置文件与游戏／服务器路径」（已配置时显示为「工作目录与配置文件路径（点此修改）」）：

- **「机体制作工作区（可沿用已有目录）」**：选择已有 `unit-families.json` 的目录以保留旧草稿、编号与历史，留空则使用 `data/units`。
- **「配套客户端目录」**：与服务端配套的客户端目录。
- **「WorldServer INI（留空只生成离线发布物）」**：留空时只做离线制作不写数据库（凭据只从本地 INI 读取，不进入玩家包）。
- *（隐藏开发字段）*：打开左下角**「开发者选项」**后才会出现**「原生定义快照目录」**、**「机体客户端 DLL（用于导出）」**与**「7-Zip 程序（可选）」**（用于解析 `.rar`）。

填好后点击**「保存位置设置」**。

## 单机体 RAR/ZIP 导入流程

1. **解析制作包**：把 `.rar`、`.zip` 或 `.sdunit.zip` 拖入上传区，或点击**「选择文件并解析」**。工具从内部 BIN 记录读取编号和字段，不按文件名猜身份。（提交 `sdgo.unit-project` `schema_version: 2` 的 `.sdunit.zip` 时，还会按失败即拒收原则强校验 `.mod` 的 `Play3DSound` 音效帧事件、44.1 kHz 单声道非静音 PCM16 `.zsd` 音频以及武器五项音频/特效字段。）
2. **选定根形态与行为类型**：单形态（变形目标为 0）自动识别；多形态须选定**「机库根形态 *」**与**「形态与变形方式」**。
3. **补齐属性与说明文字**：已读出的客户端属性只读展示；缺失的服务端字段可手动填写、通过**「补充服务端定义」**上传 JSON，或选用原版模板补齐（模板仅补空项）。选好**「物品类目参考模板」**，填写**「性能说明」**和**「使用说明」**（各最多 99 字符；不会沿用模板物品的文字）。
4. **检查缺失项与依赖**：在「缺失项与校验问题」查看缺项，通过**「补充依赖文件」**补传模型、动作、贴图、特效、SPR 或武器文件。（若技能 1/2 缺失且确定放弃，可点**「移除缺失技能 … 后导入」**；若要保留并导入新技能，请走下方批量应用流程并参考[自定义技能导入](unit-skill-import.zh-CN.md)。）
5. **游戏内试看（可选）**：点击**「保存草稿」**，再点**「准备测试预览环境」**→**「启动测试客户端试看」**，可在独立客户端内存里查看商城视图与扭蛋预览（不写服务端也不发放机体；支持**「读取测试客户端试看结果」**与**「清理过期预览文件」**）。
6. **核对图标并确认导入**：分别选择或上传商城与扭蛋 PNG（`<= 8 MiB`、`1–2048` 像素；替换借用图时切换为**「由所选源图生成对应尺寸」**），勾选**「我已核对本版本生成的商城图标。」**与**「我已核对本版本生成的扭蛋图标。」**，点**「保存草稿」**，再点**「确认并导入」**。

- **配置了 `WorldServer INI`**：在单个 SQL 事务内写入机体、武器、名称与物品类别定义（按提示刷新服务缓存；多形态图会走批量控制流程）。
- **离线模式**：仅更新工作区目录，并可点击**「下载服务端计划」**（服主专用）与**「下载玩家客户端包」**。

## 多形态类型与批量阵容应用

单形态、双形态、三阶段与一般有向形态图共用同一套协议：

| 制作类型 | `behavior_profile` | 完整记录与变形目标 |
|---|---|---|
| 单形态 | `native-single-form-v1` | `A → 0` |
| 双向双形态 | `native-linked-forms-v1` | `A → B`，`B → A` |
| 单向双形态／爆甲 | `native-one-way-forms-v1` | `A → B`，`B → 0`（参考余烬预设） |
| 自引用单记录 | `native-self-transform-v1` | `A → A` |
| 入口形态变入双向对 | `native-entry-forms-v1` | `E → A` 接入已发布 `A ↔ B`（后续往返需服务端形态图） |
| 三阶段成长 | `native-three-stage-forms-v1` | `A → B`，`B → C`，`C → 0`（参考薪火预设） |
| 有向多形态 | `native-directed-forms-v1` | `2–64` 条闭合、弱连通完整记录 |

有向多形态项目可保存条件路线。选定机库根形态后，`form_routes` 声明每条路线的当前形态、目标和触发事件。编译生成的协议包会封印客户端 `form-graphs.bin`、配套战斗机制规则（`combat-mechanics.bin` `SDGM` v2，涵盖蓄力替换武器及其骨骼挂点 `.zfx` 特效、蓄力/就绪音效与蓄力光抗/护盾穿透、浮游齐射上限、抗光束披风、耐久锁定变身与技能武器倍率；蓄力挂点特效音效与穿透规则实现灵感参考自 [孤独的厨二](https://space.bilibili.com/17327084)），以及可选的[沙盒 Lua 机体自定义脚本](unit-scripts.zh-CN.md)（`unit-scripts.bin`／`unit-scripts-authority.bin`），由对战服 `unit_catalog_server` 进行权威校验；触发条件变形后的原生重生过程会先清理悬空骨骼特效并恢复初始编队映射。

## 把批量阵容应用到服务端

任何按协议编译好的发布目录（包含 `server-plan.json`、`form-graph-requests.json` 与 `package/`，也适用于含新增技能的单个机体族）：

1. 在「机体导入」设置填写 **WorldServer INI**（应用范围涵盖该 `WorldServer` 及其同级 BattleServer、AgentServer、StoreServer）。
2. 展开**「批量阵容服务端应用（Beta）：整批机体发布包与含新技能机体部署」**，选择发布目录（**「选择目录…」**），点击**「1. 写入前检查」**查看机体族数量、共享技能／浮游／势力行变更、各 BattleServer 的 `unit_catalog_server` 状态、仍在运行的服务及冲突项（此步不写入数据库）。
3. **自行停止该服务组的全部原生服务**（Manager 不代为停止或启动游戏进程）。
4. 点击**「2. 写入服务端（需先停服）」**并核对变更确认框。工具依次写入共享技能／浮游／势力行、按依赖顺序写入各机体族、在每台 BattleServer 编译生成 `form-graphs.bin` 与 `unit-form-authority.bin` 并开启 `unit_catalog_server`。
5. 点击**「3. 核对服务端数据」**确认全部对齐，随后重启服务组，并向玩家分发通过**「下载玩家客户端包」**导出的客户端包（`Install-UnitCatalog.ps1 -ClientRoot D:/Games/SDGO`）。

批量应用成功后会自动登记给商城和扭蛋机；若是其他方式应用，点击**「登记给扭蛋机和商城」**即可读回并登记。

## 让玩家获得机体与分发

确认导入**不会自动发放机体、创建商品、定价或放入扭蛋**：

- **商城**：在「商城商品」点击**「刷新物品目录」**，选择新机体物品类别，**「新增商品」**、设价并**「应用到游戏」**。
- **普通／自定义扭蛋**：在「机体导入」点击**「同步已确认机体与扭蛋头像」**，再进入「扭蛋机」选槽位、设权重、编译并导入。（C/B/A 级可放进自定义普通槽；S 级遵循 SR/SS 规则。）
- **独立活动机**：进入「扭蛋机」→「独立活动扭蛋机」→「批量阵容的 S 级机体」生成草稿，随时可用「更换活动海报」／「上传正式海报」替换为 `361×322` 海报。
- **设计图、技能与图鉴**：制作项目支持 3–5 材料设计图与 `metadata.ace_pilot` 王牌驾驶员名称；新增 kind 13 技能与武器回调见[自定义技能导入](unit-skill-import.zh-CN.md)，收藏机与来源展示见[收藏扭蛋](collection-capsule.zh-CN.md)与[机体获得方式](acquisition-sources.zh-CN.md)。
- **玩家安装**：玩家关闭游戏后在 Manager「游戏功能」→**「导入功能扩展包」**安装，或运行 `powershell -NoProfile -ExecutionPolicy Bypass -File Install-UnitCatalog.ps1 -ClientRoot D:/Games/SDGO`（加 `-Uninstall` 卸载）。请定期备份服主工作区。

## 技术细节

### 常见问题与错误码

| 日志／错误码 | 含义与处理 |
|---|---|
| `native unit catalog registered: ...` | `sdgo/logs/sdgo.log` 显示导入机体已成功加载。 |
| `unit <id> weapon <id> is unavailable` | 客户端包与服务端数据不配套，缺少引用武器、形态或物品类别。 |
| `native allocation failed` / `insertion failed` | 原生注册失败，客户端中止启动以免半套机体进入游戏。 |
| `unsupported_forms` | 与所选 `behavior_profile` 形态数量或拓扑不符（2 条以上一般图请改用 `native-directed-forms-v1`）。 |
| `id_native` | 原生全局树跨类型编号冲突（机体号也必须在 `10001..30000` 域内，请用 `owner.units.relocation.plan` 重编号）。 |
| `weapon` | 须同时提供完整客户端 kind 10（1871 字节）记录、服务端行及脚本／浮游／特效依赖。 |
| `field_invalid` | 按 SQL 列类型与范围修正（如 `UserGradeLimit` 为 SQL `int`，`SallyReady` 为单字节）。 |

### 容量、编码与底层接口

- **客户端 Mod 设置（「游戏功能」→「机体导入」→「设置」）**：**「机体目录功能」**（`Enabled`，默认开启）与**「有向多形态模型链（需服务端形态图授权）」**（`FormChains`，默认开启，依赖 `transform_input_fix` `>= 1.1.0`）。
- **包大小与目录上限**：主包 `<= 32 MiB`（解包 `<= 128 MiB`、512 文件）。客户端 `SDGOUN1` 目录全发布者合计最多 `8,192` 条记录、负载 `64 MiB`；资源归档（`resource-overlay.ini`、`resources.zdx`、`resources.zpk`，大包按 `resources.<k>.zpk` 分段）通过 `SdgoGetResourceOverlayBrokerV1` 与扭蛋目录共用资源读取器。
- **名称编码限制**：服务端 `varchar` 内部名必须为 ASCII；中文名写入客户端 UTF-16 记录与 `tbl_UnitNames.NameCN`（含 NUL 上限：机体/武器/物品 `+5`/`+105`/`+205` 限 `50` 单元；技能 `+5` 限 `50` 单元，`+531` 原生详情首段显示限 `100` 单元、完整说明槽位校验跨度 `300` 单元；kind 34 `性能`/`使用` 位于 `+0xD6`/`+0x19E` 各限 `100` 单元）。
- **设计图、形态图许可与脚本**：`sdgo.unit-blueprint-client-templates/2`、`SDGOUA2` 宿主许可、`SDGOPR1` 初始化脚本、`owner.units.effect_resources` 与 `owner.units.batch_server` 详见[原生机体包接口](unit-import-protocol.zh-CN.md)。
- **GameTest 验证与原生头像截取**：在独立测试环境使用 `tools/game_test.py`（开启 `UnitPresentations=1`、`CaptureNativeFrames=1`、`UnitPortraits=1`，再用 `python -m tools.game_test_portraits --run-dir build/game-test-runs/unit-check --unit <root-unit-id> --output build/native-unit-portraits/new-unit` 截取；详见[原生测试说明](game-test.zh-CN.md)）。

## 一次性对战任务的机体奖励

内容作者可在机体目录里追加类型为 `0x33` 的任务记录。客户端在注册前核对原生任务编号、文字、对战条件和奖励引用。奖励必须指向已登记的机体物品，目标机体也必须存在。已有编号不会被替换。

配套服务端定义由服主单独部署。只分发客户端记录不会设置服务器进度或发放机体。默认由服务端按原生规则发放。服主也可为指定任务开启[礼物盒领取](quest-gifts.zh-CN.md)。

> 对战累计解锁机体的交互体验参考 B 站作者 **[孤独的厨二](https://space.bilibili.com/17327084)** 的设计，并按原生客户端的目录注册流程独立重写。
