# SDGO Mod 框架

为 SD敢达 Online 客户端和私服提供基础修复、玩法扩展和管理工具。
非官方爱好者项目，不包含游戏文件。[English](README.md)

[安装说明](docs/setup.zh-CN.md) · [SDGO Mod Manager](docs/mod-manager.zh-CN.md) · [最新发布](https://github.com/crabsatellite/SDGO-Mod-Framework/releases/latest)

## 重点功能

| [三种强化体系，一个客户端](docs/over-custom.zh-CN.md) | [扭蛋机编辑器](docs/capsule-catalog.zh-CN.md) |
|:---:|:---:|
| [![三种强化体系，一个客户端](docs/room-systems-demo.webp)](docs/over-custom.zh-CN.md) | [![扭蛋机编辑器](docs/capsule-editor-demo.webp)](docs/capsule-catalog.zh-CN.md) |
| 同一客户端共存 OC、G改 1.0 与 G改 2.0，按房间选择体系。G改 1.0 需配套规则。 | 编辑机台名称、价格与奖池权重，预览卡面并保存配置。 |

| [机体导入](docs/unit-import.zh-CN.md) | [商城商品管理](docs/shop-catalog.zh-CN.md) |
|:---:|:---:|
| [![机体导入](docs/unit-import-demo.webp)](docs/unit-import.zh-CN.md) | [![商城商品管理](docs/shop-catalog-demo.webp)](docs/shop-catalog.zh-CN.md) |
| 解析机体制作包，核对形态与依赖，预览商城和扭蛋图标。 | 内置五个可编辑商品预设，首次绑定空工作区自动上架；也可新增商品。 |

| [对战 AI](docs/pvp-ai.zh-CN.md) | [任务 AI 僚机](docs/coop-wingmen.zh-CN.md) |
|:---:|:---:|
| [![对战 AI](docs/pvp-ai-demo.webp)](docs/pvp-ai.zh-CN.md) | [![任务 AI 僚机](docs/coop-wingmen-demo.webp)](docs/coop-wingmen.zh-CN.md) |
| AI 对手与队友，在原生对战中交战。 | 任务中与 AI 僚机协同作战。 |

| [副官与能力管理](docs/operator-assistant.zh-CN.md) | [机库管理](docs/hangar-manager.zh-CN.md) |
|:---:|:---:|
| [![副官与能力管理](docs/operator-manager-demo.webp)](docs/operator-assistant.zh-CN.md) | [![机库管理](docs/hangar-manager-demo.webp)](docs/hangar-manager.zh-CN.md) |
| 配置副官显示、能力、补给掉落与发放方式。 | 在机体管理页整理机库、预览并兑换重复机体，并在服主面板批量清理重复设计图返还 GB。 |

[玩法扩展](#玩法扩展) · [玩家辅助与界面](#玩家辅助与界面) · [服主管理与内容编辑](#服主管理与内容编辑) · [联机与更新](#联机与更新) · [基础修复](#基础修复) · [开发诊断](#开发诊断)

## 开始使用

**玩家：**

1. 准备兼容的原版客户端，打开框架包里的 **SDGO Mod Manager.exe**（或客户端目录顶部的 **0_更新与管理**）。
2. 点击顶部**「添加目录」**选择客户端目录，打开左下角**「更新」**中的**「玩家联机同步：安装并跟随服主配置」**，填写服主提供的配置地址（或离线配置文件路径），点击**「一键安装／跟随服主配置」**取得服主选定的 Mod、共享配置和素材。
3. 以后照常双击 `GOnline.exe` 启动游戏：Manager 会显示更新进度、校验文件并自动打开游戏，同时保留个人设置。详见[安装与启动前更新](docs/owner-updates.zh-CN.md)。

**服主：**

1. 从客户端目录顶部的 **0_更新与管理** 或框架包内的 **SDGO Mod Manager.exe** 打开管理界面，用**「添加目录」**加入客户端和服务端目录。
2. 默认处于**「单机／官方默认」**模式；在**「更新」**中选择**「服主 DIY」**即可自行接管维护配置、自定义内容和兼容性。
3. [本服程序包](docs/owner-programmes.zh-CN.md)与[服主配置档](docs/owner-updates.zh-CN.md)分别维护程序和内容，玩家只需跟随一个配置地址；「仅本地」扩展留在服主本机，不会打包分发。

兼容性基于 B 站 UP 主屮仔丿发布的 **SD敢达 Ultimate Repack**（[视频 BV1Qa4y1z7eW](https://www.bilibili.com/video/BV1Qa4y1z7eW/)），
具体程序版本见[支持的游戏版本](docs/setup.zh-CN.md#支持的游戏版本)。本项目不提供原版客户端或服务端。

未标注阶段的功能为 **Stable**，Manager 默认安装 Stable。**Beta** 表示基本流程仍在开发，需在 Manager 切换到 Beta 通道；
**Experimental** 为开发诊断工具，不随常规更新安装。具体设置、兼容性与排错见各功能介绍页。

## 玩法扩展

新增战斗规则、AI、成长与奖励，以及玩家之间的互动。

| 功能 | 简介 |
|---|---|
| [对战 AI](docs/pvp-ai.zh-CN.md) <!-- catalog: `pvp_ai`、`match_ai` --> | 房名写 `!ai` 加入 AI 对手和队友，支持原版计分、坠落判死、扣命及原版出生点复活，可设置补位方式和数量 |
| [任务 AI 僚机](docs/coop-wingmen.zh-CN.md) <!-- catalog: `coop_ai`、`mission_ai` --> | 任务房名写 `!ai hard` 可选 Hard，AI 按玩家生命额度复活；`!ai3 inf` 开启无限复活，并支持任务目标优先、高体形 Boss 垂直瞄准钳位与空闲 V 字编队护航 |
| [PvE AI TAB 队友列表](docs/pve-ai-scoreboard.zh-CN.md) <!-- catalog: `pve_ai_scoreboard` --> | 自动把已注册的 AI 队友加入原生 PvE TAB 列表；存活或等待复活时都显示名字、机体、击破、助攻和分数 |
| [战斗 AI 难度](docs/battle-ai.zh-CN.md) <!-- catalog: `battle_ai`、`battle_ai_server` --> | 基于原生纯 C++ 战术决策引擎提供 Easy／Medium／Hard 三档难度，支持三职业定位、近战立回与防反、实时投射物闪避、小队救援与包抄、高台攀爬及塌陷地板推进脱险 |
| [王牌驾驶员 AI](docs/ace-ai.zh-CN.md) <!-- catalog: `ace_ai`、`ace_ai_server` --> | 对战 AI 与我方任务僚机可按服主配置成为有姓名的王牌驾驶员，难度、HP 与普通攻击倍率由服务端统一决定；搭配战斗 AI 时启用 6 种王牌战术人格与属性克制偏好 |
| [任务行为版本](docs/mission-behavior.zh-CN.md) <!-- catalog: `mission_behavior`、`mission_behavior_server` --> | 统一选择任务 AI 与刷怪使用 OC 原版行为或现有行为，客户端与全部 Battle 频道同步 |
| [原版任务生命次数](docs/mission-lives.zh-CN.md) <!-- catalog: `mission_lives` --> | 按任务和难度单独修改原版合作任务的每局生命次数 |
| [AI 机师互动台词（可选）](docs/ai-dialogue.zh-CN.md) <!-- catalog: `ai_dialogue` --> | AI 机师按战况和机体人设说台词、给队友建议；需自填 DeepSeek 密钥，默认关闭 |
| [每局随机机体](docs/room-random.zh-CN.md) <!-- catalog: `room_random`、`room_random_client` --> | 房名写 `!rand`，每局从各自机库随机选择出击机体或战舰编队 |
| [完整对战 All Map](docs/all-maps.zh-CN.md) <!-- catalog: `all_maps` --> | 房间选择 All Map 时从完整原生对战地图目录抽取，任务专用图仍留在任务模式 |
| [等候室房主按 M 键随机换图](docs/waitroom-random-map.zh-CN.md) <!-- catalog: `waitroom_random_map` --> | 普通对战房房主按 `M` 键即可从当前模式可用地图池随机切换下一张地图 |
| [三种强化体系，一个客户端](docs/over-custom.zh-CN.md) <!-- catalog: `oc_custom_client`、`oc_custom_server`、`oc_custom_battle` --> | 按房间选择 OC、G改 1.0 或 G改 2.0，各套配装独立保存。支持 OC 加点、挑战、EX 技能、成功卡和保护卡、六维图与部件查看。整备室可按等级批量使用经验罐，或花 G 币填充空罐。两个入口随经验页滑入 |
| [新手保护](docs/newcomer-protection.zh-CN.md) <!-- catalog: `newcomer_protection`、`newcomer_protection_client` --> | 为服主指定玩家配置任务和对战的生命、普通武器伤害倍率，并在客户端自动同步完整生命条；必杀维持原规则，名单仅留服务端 |
| [好友机体赠送（可选）](docs/friend-unit-gift.zh-CN.md) <!-- catalog: `friend_unit_gift_client`、`friend_unit_gift_server` --> | 右键在线或离线好友并在机体管理中选机赠送，对方可在保管库接收或退还；默认关闭，需由服主开启 |
| [机体外观](docs/unit-appearance.zh-CN.md) <!-- catalog: `unit_appearance_client`、`unit_appearance_server` --> | 涂装支持原生色卡与 RGB 模式，纹章页可编辑最多 20 层贴花（支持拐角贴合、磨损、排序与可配置消耗），并同步到房间和战斗 |
| [收藏扭蛋](docs/collection-capsule.zh-CN.md) <!-- catalog: `collection_capsule` --> | 优先补图鉴的活动机台；服主可设除外名单，图鉴获取说明随实际奖池自动更新；价格和次数可配置，默认每周 15 次 |
| [扭蛋连抽](docs/capsule-multipull.zh-CN.md) <!-- catalog: `capsule_multipull_client`、`capsule_multipull_server` --> | 按余额和收藏剩余次数显示可抽数量，确认总价后一次抽 1–10 次，逐张查看奖励和去向，同步机体后可再抽，悬停时保留原生按钮外沿的亮边。 |
| [任务领取与礼物盒](docs/quest-gifts.zh-CN.md) <!-- catalog: `quest_gifts_client`、`quest_gifts_server` --> | 服主按任务选择原生领取或系统礼物邮件，核对已寄出数量，保留原有任务进度规则 |
| [可重复使用机师装备](docs/pilot-equipment.zh-CN.md) <!-- catalog: `pilot_equipment_client`、`pilot_equipment_server` --> | 在游戏内机体详情页为任意已持有机体自由装配或调换服主配置的机师技能，对局结算自动保留且拆机不丢机师，触发觉醒时同步播放语音与 HUD 切入立绘 |
| [战斗贡献奖励](docs/battle-rewards.zh-CN.md) <!-- catalog: `battle_rewards` --> | 按贡献发放 GB/MB，可配置人数倍率与按账号去重的聚会奖励 |
| [每日双倍时间](docs/daily-rewards.zh-CN.md) <!-- catalog: `daily_rewards` --> | 每天固定时段（默认 18:00–22:00）战斗 GB 和经验翻倍 |

<a id="long-room-title-commands"></a>

房名里的玩法与 AI 参数可组合使用，见[房名指令](docs/room-commands.zh-CN.md)。

## 玩家辅助与界面

帧率、显示、机库与领取操作等日常使用功能。

| 功能 | 简介 |
|---|---|
| [FPS 上限](docs/fps-limit.zh-CN.md) <!-- catalog: `fps_limit` --> | 提高渲染帧率上限，保留原生游戏速度 |
| [原生无边框显示](docs/native-display.zh-CN.md) <!-- catalog: `native_display` --> | 按显示器适配无边框窗口、游戏内切换分辨率与窗口模式、铺满菜单、宽屏战斗和胜利演出、昼夜光影、场景投影、精细材质与材质包、机体战损、建筑倒塌、逐图天空、天气、水面与环境音效、可选 2×/4× 离屏 MSAA 抗锯齿、独立 HUD 缩放与自定义本地界面贴图 |
| [战斗飘血真实伤害数值](docs/damage-numbers.zh-CN.md) <!-- catalog: `damage_numbers` --> | 在战斗中实时读取机体真实血量扣除并弹出上浮飘血伤害数值（高额金字突出，可选自伤、友军受击与回血显示） |
| [战斗三维运动残影特效](docs/motion-echo.zh-CN.md) <!-- catalog: `motion_echo` --> | 在 Trans-Am、MEPE、超级模式、光之翼与仅己方可见隐身状态下抓取即时 3D 动作网格与矩阵绘制渐变运动残影 |
| [机库管理](docs/hangar-manager.zh-CN.md) <!-- catalog: `hangar_manager` --> | 整理机库、预览并兑换重复机体（支持导入机体，同步进度与缺页补查），并在服主面板批量清理重复／已有机体设计图返还 GB |
| [保管库一键领取](docs/storage-claim.zh-CN.md) <!-- catalog: `storage_claim` --> | 在保管库页内确认一次，按顺序领取当前页签全部分页的物品或礼物，关窗后在后台继续 |
| [自动机库容量](docs/hangar-capacity.zh-CN.md) <!-- catalog: `hangar_capacity` --> | 按账号持有数量与预留空位自动将机库从 `1200` 扩充至最高 `6000` 格，并支持超 1200 分页与换槽（WorldServer） |
| [商城汉化与中文检索](docs/shop-localization.zh-CN.md) <!-- catalog: `shop_localization` --> | 汉化名称、说明和预览，支持中文组合检索（商城搜索跳过聊天屏蔽字并在提交后保留关键词）；Manager 可检查词典与内容文本异常 |
| [原版贴纸名称汉化](docs/sticker-localization.zh-CN.md) <!-- catalog: `sticker_localization` --> | 独立开关汉化原版贴纸名称及全部精确商城分类，保留自定义名称和未知条目 |
| [原生界面中文汉化](docs/ui-localization.zh-CN.md) <!-- catalog: `ui_localization` --> | 汉化原版泰文／韩文按钮、活动获得说明与较长系统提示，保留简单英语和原版图片；自定义内容随内容包分发 |
| [机体获得方式](docs/acquisition-sources.zh-CN.md) <!-- catalog: `acquisition_sources` --> | 汇总任务奖励、扭蛋、商城和副官来源，以及设计图合成与取得方式；各功能可选联动 |
| [机体图鉴](docs/encyclopedia.zh-CN.md) | 按机体或武器反查所有形态，收藏常用机体，查看六维雷达、技能、任务奖励、设计图和奖池配置占比 |
| [长房名](docs/room-titles.zh-CN.md) <!-- catalog: `room_titles`、`room_titles_agent`、`room_titles_server` --> | 普通、AI、队伍及任务房的建房、设置和改名入口支持最长 128 字 |
| [登录机体展示](docs/login-showcase.zh-CN.md) <!-- catalog: `login_showcase` --> | 选择登录页面展示哪些机体：按等级、全部、最近注册或指定名单，默认 SS/SR/SU |

## 服主管理与内容编辑

自定义内容从[入口对照与隐私边界](docs/content-boundaries.zh-CN.md#自定义文件的导入入口)开始。
副官、地图、机体／技能、设计图、商城和扭蛋指南都附带可直接对照的示例，清楚区分原素材、编辑草稿和发给玩家的运行包。

在 SDGO Mod Manager 编辑和发布服务器内容，供玩家安装使用。

| 功能 | 简介 |
|---|---|
| [商城商品管理](docs/shop-catalog.zh-CN.md) <!-- catalog: `shop_catalog` --> | 内置五类可编辑预设；大目录分页与搜索、空闲编号分配及共享记录冲突保护（WorldServer） |
| [扭蛋机编辑器](docs/capsule-catalog.zh-CN.md) <!-- catalog: `capsule_catalog` --> | 编辑 35 台默认奖池、价格、权重和获取途径。编译时让活动奖励分布更均匀，配套安装两端数据。 |
| [自定义贴纸导入](docs/sticker-import.zh-CN.md) <!-- catalog: `sticker_catalog` --> | 从透明图片制作纹章，设置首次放置尺寸并应用两端定义；内置可编辑的公开示例 |
| [机体族导入](docs/unit-import.zh-CN.md) <!-- catalog: `unit_catalog`, `unit_catalog_server` --> | 导入单形态、双形态、三阶段与有向多形态协议包，支持一次性对战任务的机体奖励记录、条件换装路线、数据驱动战斗机制（`combat-mechanics.bin`，含 `SDGM` v2 蓄力特效／音效与穿盾／穿透）与[沙盒 Lua 机体自定义脚本](docs/unit-scripts.zh-CN.md)（`unit-scripts.bin`），生成同版服务端形态图与准入规则，组合[自定义技能、图标及配套效果参数](docs/unit-skill-import.zh-CN.md)，检查参数与武器回调资源；随附公开AR成长机、BR爆甲演示预设 |
| [地图与任务导入](docs/map-import.zh-CN.md) <!-- catalog: `map_catalog`, `map_catalog_server` --> | 在 Manager 导入对战地图与分阶段任务，支持行进过场、指挥官提醒、守卫与撤离目标、门板、传送台、发光材质、点光源、掉落及模型地板碰撞（作者请先看[对战地图制作指南](docs/map-pvp-authoring.zh-CN.md)）；附 OPEN 地图与 8 阶段任务源码示例 |
| [副官与能力管理](docs/operator-assistant.zh-CN.md) <!-- catalog: `operator_catalog`、`operator_catalog_server` --> | 在 Manager 编辑副官外观、能力、补给掉落和商城草稿，导入分享包并发布配套内容 |
| [AI 机体清单（可选）](docs/ai-catalog.zh-CN.md) <!-- catalog: `ai_catalog` --> | 把服务器可出击的机体加入 AI 机体池 |
| [公告与展示规则](docs/announcements.zh-CN.md) <!-- catalog: `announcements` --> | 登录时显示一次资讯简报；可选在游戏内按时段和事件展示服主公告 |
| [客户端资源容量](docs/client-resource-capacity.zh-CN.md) <!-- catalog: `resource_worker` --> | 开启 4GB 大内存支持 (LAA)，并为大地图包启用游戏运行时的 64 位资源后台 |
| [新账号起始配置](docs/new-account-profile.zh-CN.md) <!-- catalog: `new_account_profile` --> | 设置新账号的起始货币、军衔和赠送机体 |
| [节日与生日赠礼](docs/calendar-gifts.zh-CN.md) | 在 Manager 配置节日、生日或指定日期的机体与道具赠礼，发到符合条件玩家的保管库 |

## 联机与更新

连接服务器、安装程序，以及同步服主选定的配置与内容。

| 功能 | 简介 |
|---|---|
| [FRP 联机](docs/frp-distribution.zh-CN.md) <!-- catalog: `net_route`、`agent_udp_pool` --> | 通过服主的 Sakura FRP 等 TCP/UDP 转发连接服务器 |
| [Mod 安装与更新](docs/mod-manager.zh-CN.md) | 在 Manager 安装、启停和配置官方或导入的模组，选择正式版 Stable／测试版 Beta 更新通道 |
| [服主配置与自动更新](docs/owner-updates.zh-CN.md) | 导入服主配置地址，同步共享设置和自定义内容；启动前显示进度并完成校验 |
| [本服程序包](docs/owner-programmes.zh-CN.md) | 服主选定官方基线与本服补丁版本，和内容一起交付给玩家 |

## 基础修复

修复已有功能的崩溃、卡死、断线与显示错误。

| 功能 | 简介 |
|---|---|
| [战斗头顶机体名称完整显示](docs/nameplate-width-fix.zh-CN.md) <!-- catalog: `nameplate_width_fix` --> | 长机体名称超出 256 像素时自动加宽头顶文字纹理与公告板，避免左右截断 |
| [任务界面与脚本计时修复](docs/mission-timer-sync.zh-CN.md) <!-- catalog: `mission_timer_sync` --> | 让右上角任务计时与中央红字倒计时同步，并修复任务脚本计时器跨整点回绕卡阶段 |
| [任务过场失控与玩家列表保护](docs/mission-cutscene-fix.zh-CN.md) <!-- catalog: `mission_cutscene_fix` --> | 修复任务第 2–8 阶段自然过场后失控，并阻止重复写入玩家列表及空对象隐藏导致的崩溃 |
| [血量被动技能生命周期修复](docs/skill-lifecycle-fix.zh-CN.md) <!-- catalog: `skill_lifecycle_fix` --> | 修复血量阈值被动在复活或回血超阈值后残留生效，以及零血时未清理或误触发的问题 |
| [中文输入法候选与提交修复](docs/ime-fix.zh-CN.md) <!-- catalog: `ime_fix` --> | 恢复候选窗请求，按旧拼音范围提交中文，保留英文和数字前后缀 |
| [输入法卡死修复](docs/findwindow-fix.zh-CN.md) <!-- catalog: `findwindow_fix` --> | 防止讯飞等输入法让整合包客户端卡死或崩溃 |
| [启动崩溃修复](docs/startup-crash-fix.zh-CN.md) <!-- catalog: `startup_crash_fix` --> | 修复缺失机体和 DirectSound 重复清理引发的启动闪退 |
| [房间窗口初始化保护](docs/waitroom-window-fix.zh-CN.md) <!-- catalog: `waitroom_window_fix` --> | 修复建房成功后客户端偶尔直接退出 |
| [原生数据与生命周期修复](docs/native-data-guard.zh-CN.md) <!-- catalog: `native_data_guard` --> | 等待初始库存同步后再切页或入房，防止数据缺失和光束伤害越界导致闪退，并保存缺失弹体记录的错误报告 |
| [机库三维预览加载保护](docs/hangar-preview-guard.zh-CN.md) <!-- catalog: `hangar_preview_guard` --> | 列表及主展示的图形加载失败时安全清理、沿用原生缩略图或空模型分支，并在商城翻页后主动触发零引用 OBS 与图形资源回收以缓解 32 位内存增长 |
| [特殊攻击目标选择保护](docs/special-target-guard.zh-CN.md) <!-- catalog: `special_target_guard` --> | 随机目标数量非法时，使用已有原生失败结果阻止越界读取 |
| [场景登记生命周期修复](docs/scene-lifecycle-fix.zh-CN.md) <!-- catalog: `scene_lifecycle_fix` --> | 修复场景对象切换区域后偶发的清理闪退 |
| [多人加载同步修复](docs/loading-sync-fix.zh-CN.md) <!-- catalog: `loading_sync_fix` --> | 修复多人开局时偶发卡在加载画面（BattleServer） |
| [异常断线登录恢复](docs/login-recovery.zh-CN.md) <!-- catalog: `login_recovery`, `login_recovery_client` --> | 异常断线后重新登录被拒或卡在等待时，清理旧会话并自动有限重试 |
| [好友列表修复](docs/friend-list-fix.zh-CN.md) <!-- catalog: `friend_list_fix`、`friend_list_client_fix` --> | 保留离线好友、当前名字和军衔，兼容更宽的角色名字段；恢复主页面 USER LIST 的中文菜单及原生聊天界面 |
| [缺失动画的变形卡死修复](docs/transform-input-fix.zh-CN.md) <!-- catalog: `transform_input_fix` --> | 阿普萨拉斯 III 或已登记导入形态链缺少过渡动画时，恢复原生状态退出，解除移动与攻击锁定 |
| [军衔回退修复](docs/rank-progression-fix.zh-CN.md) <!-- catalog: `rank_progression_fix` --> | 防止战斗结算降低已有军衔（WorldServer） |
| [大厅、战斗与结算背景音乐](docs/lobby-music-fix.zh-CN.md) <!-- catalog: `lobby_music_fix` --> | 恢复首次登录大厅曲目，并可分别为大厅、战斗与结算指定 `BGM\*.mp3` 或 `random` 随机曲库播放 |
| [活动扭蛋币种显示](docs/capsule-currency-fix.zh-CN.md) <!-- catalog: `capsule_currency_fix` --> | 9301 号机在列表和购买确认框中显示为 99 代币 |
| [商城租赁与中文选项修复](docs/shop-labels.zh-CN.md) <!-- catalog: `shop_labels` --> | 显示租赁/永久、实际数量和中文选项名 |
| [商城图片文字汉化](docs/shop-art-localization.zh-CN.md) <!-- catalog: `shop_art_localization` --> | 汉化受支持涂料图片内的军衔文字 |
| [中继日志修复](docs/agent-relay-log-fix.zh-CN.md) <!-- catalog: `agent_relay_log_fix` --> | 修复 Agent 中继日志读取无效内存 |
| [Agent 房间视图错误转发修复](docs/agent-room-view-error-fix.zh-CN.md) <!-- catalog: `agent_room_view_error_fix` --> | 修复房间操作时弹出与实际情况无关的错误（AgentServer） |
| [服务端网络缓冲池与解包线程安全修复](docs/server-net-safety.zh-CN.md) <!-- catalog: `server_net_safety` --> | 为 AgentServer/WorldServer 全局发送缓冲池加锁，并为 Agent 工作线程隔离解密缓冲区以支持多玩家并发操作 |
| [本地崩溃诊断包与详情窗口](docs/crash-reporting.zh-CN.md) | 异常退闪前将 `crash.dmp`、刷新后的日志与分层 Mod 清单脱敏打包至 `sdgo\logs\crashes\*.zip`，客户端弹出本地诊断详情窗口 |

## 开发诊断

供开发者分析协议、定位问题和执行原生自动化测试。

| 功能 | 简介 |
|---|---|
| [网络诊断](docs/net-probe.zh-CN.md) <!-- catalog: `net_probe` --> | 记录客户端发出的封包，用于分析协议 |
| [扭蛋价格探针（Experimental）](docs/capsule-price-probe.zh-CN.md) <!-- catalog: `capsule_price_probe` --> | 只读记录扭蛋列表价格标签的刷新 |
| [GameTest（Experimental）](docs/game-test.zh-CN.md) <!-- catalog: `appearance_probe`、`game_test_client`、`game_test_server` --> | 原生登录、入房、Ready、单客户端与多客户端协同对战，以及页面检查 |

## 项目文档

[构建与开发接口](docs/framework.md) · [贡献与 AI 披露规则](docs/contributing.zh-CN.md) · [配置与排错](docs/setup.zh-CN.md)

MIT，见 [LICENSE](LICENSE)。第三方许可见 [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md)。

框架、SQL、服主内容和个人数据的归属见[内容边界](docs/content-boundaries.zh-CN.md)。
