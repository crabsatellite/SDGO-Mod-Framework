# 战斗 AI 难度

[English](battle-ai.md) · [返回功能目录](../README.zh-CN.md)

为[对战 AI](pvp-ai.zh-CN.md) 与[任务 AI 僚机](coop-wingmen.zh-CN.md)提供 **Easy / Medium / Hard** 三档难度，让机器人根据当前出击机体、形态与武装自动选择走位、瞄准、换形态和必杀策略。

- **房主选择：** 直接在房名的 `!ai` 指令中写难度，朋友无需逐人改本地配置。
- **玩家与房主可调：** 在客户端「战斗 AI 难度 · 客户端」设置默认难度、自动换形态以及 Medium 起手间隔。
- **服主配置：** 在对战服务器「战斗 AI 资源规则 · 对战服务端」保持开启，使 AI 按玩家规则积累 SP 并使用部件与道具。

| 组件 | 安装位置 | 职责 |
|---|---|---|
| `battle_ai` | 每个参战客户端 | 房主端 AI 决策、瞄准与弹道预判、地形寻路与自动选形态 |
| `battle_ai_server` | 对战服务器 | 为 AI 应用玩家 SP 规则、合法部件与限次战斗道具 |

需要同时安装同版本的 `pvp_ai`（服务端）与 `match_ai`（客户端）。玩家通过服主提供的客户端包或更新获得 `battle_ai`。

## 三档难度对比

| 维度 | Easy | Medium（默认） | Hard |
|---|---|---|---|
| **定位** | 原版 AI | 普通高手（机体 Lv12） | 极致高手（机体 EX13） |
| **攻击节奏** | 原版 AI 脚本节拍 | 原生 C++ 策略连续决策；两次新普通攻击起手默认至少间隔 **600 毫秒** | 原生条件允许时由 C++ 引擎连续发起攻击请求与合法衔接 |
| **瞄准与选敌** | 原版瞄准 | 转向重置速度与周期反折弹道预判、落地硬直反打、动态换弹射程收缩、低血量集火 | 同左，并共享队友视野、按王牌属性克制选敌以及高体形任务目标垂直瞄准钳位 |
| **走位与防御** | 原版寻路 | 三职业定位（`Marksman`/`Skirmisher`/`Brawler`）、滞回气槽管理、实时投射物射线侧闪、`480` 半径防背击移位、格斗游戏式近战立回（试探/诱招/打康/防御）与反突脸拉扯 | 空中横摆、掩体探头、绕后、走 A、盾面朝向、`1200` 半径拉扯、完整连段、近距甩刀与小队协同（含救援真人队友 `Rescue`、包夹 `Pincer` 与起身压制） |
| **自动选形态** | 原版行为 | 开启**「自动选择战斗形态」**时按冷却、射程与弹药滞回切换 | 开启时自动切换 |
| **必杀（SP）** | 原版规则 | 被抓或受高压时防御性反控/解围 | 除解围外，对手受控或出刀破绽时主动释放 |
| **部件与道具** | 原版 NPC 规则 | 不额外加装 | 装备 1 个玩家合法部件（新人类觉醒或格斗术）+ 1 种限次道具（瞬移或海市蜃楼，原生冷却 50/45 秒） |
| **地形与脱险** | 原版路点 | 地形/实体寻路、分路巡逻与防绕圈探索、避开死亡区、塌陷地板飞向落点、使用地图推进装置 | 同左，外加合法原生 3D 高台攀爬与占高点压制、防空斩闪避及任务空闲 V 字编队回位 |

## 房名选择难度

房主把难度写在 `!ai` 参数段内（下一个 `!指令` 之前）。房名指定的难度会覆盖房主客户端的本地默认设置。

| 房名示例 | 效果 |
|---|---|
| `!ai` / `!ai3` | 按现有规则加 AI，使用默认 **Medium** |
| `!ai3 easy` | **Easy**（原版 AI） |
| `!ai e3 a1 medium` | 3 个敌人、1 个队友，**Medium** 难度 |
| `!ai3 hard` | 3 个 **Hard** 难度敌人 |
| `!ai coop e4 lv4 hard` | 真人同队，对战 4 个 4 级池 **Hard** 敌人 |

- `easy`、`medium`、`hard` 必须紧跟在 `!ai` 后、下一个 `!指令` 前；`!ai !rand hard` 中的 `hard` 在 `!rand` 后面，不会开启 Hard。
- `lv1`–`lv5` 仅选择 NPC 机体池，不代表强化等级或 AI 难度。
- 启用[长房名三端配套](room-titles.zh-CN.md)后，可从完整房名（最多 128 个字，中英文混合总长度不超过 512 字节 UTF-8）读取难度，例如 `朋友高手练习局 !ai e2 a1 lv4 hard !rand`。

## Manager 设置方法

### 客户端（「战斗 AI 难度 · 客户端」）

1. 打开 SDGO Mod Manager，选择游戏客户端，进入左侧**「游戏功能」**。
2. 打开**「战斗 AI 难度 · 客户端」**→**「设置」**：
   - **「启用战斗 AI」**：默认开启；关闭后恢复原版 AI 控制（**「即时生效」**，保存后约 2 秒内自动生效）。
   - **「自动选择战斗形态」**（**「即时生效」**，保存后约 2 秒内自动生效）：默认开启，作用于 Medium 和 Hard。AI 会根据距离与剩余弹药在可行形态间切换，同时保留单向卸甲与技能变身限制。
   - **「默认战斗难度」**：可选 `Easy`、**`Medium`**（默认）或 `Hard`（**「即时生效」**，保存后约 2 秒内自动生效；房名显式写了难度时以房名为准）。
   - **「中等难度：普通攻击最短间隔（毫秒，0 = 连续起手）」**（**「即时生效」**，保存后约 2 秒内自动生效）：默认 **`600`**，范围 `0`–`2000`。仅作用于 Medium，在未处于攻击动作时拉开新普通起手的间隔，不打断近战连段、蓄力/光束、必杀或移动；设为 `0` 恢复连续起手，Hard 忽略此项。
3. 点击**「保存设置」**。

其余微调参数与诊断日志在打开左下角**「开发者选项」**后显示。

### 服务端（「战斗 AI 资源规则 · 对战服务端」）

在每台对战服务器的**「游戏功能」**中打开**「战斗 AI 资源规则 · 对战服务端」**→**「设置」**，保持**「启用战斗 AI」**开启（**「重启后生效」**）。启用后，PvP 机器人可从零开始通过攻/受击积累 SP，并按玩家规则扣费和使用部件与限次道具。

## 常见调校场景

- **新手或休闲练习局：** 在客户端**「战斗 AI 难度 · 客户端」**把**「中等难度：普通攻击最短间隔（毫秒，0 = 连续起手）」**调大到 **`1000`**（点击**「保存设置」**后 2 秒内即时生效），建房写 `!ai coop` 或 `!ai e3 a1 medium`。AI 依然会走位、瞄准与防背击，但普通攻击节奏更温和，给新手留出反应时间。
- **高强度挑战局：** 保持客户端默认设置并确认服务端**「战斗 AI 资源规则 · 对战服务端」**已启用，建房写 `!ai coop e4 lv4 hard`，即可体验 EX13 属性、带甩刀/盾防和瞬移/海市蜃楼的高手 AI。

## 排错

- **房名写了 `hard` 但感受没变化：** 确认 `hard` 写在 `!ai` 后面而非 `!rand` 后面（如 `!ai3 hard`），确认客户端**「战斗 AI 难度 · 客户端」**和服务端**「战斗 AI 资源规则 · 对战服务端」**均已启用，且房主与各端版本配套。
- **行为仍像原版 Easy：** 确认房名里没有 `easy`，确认你是当前房主（仅房主端运行 PvP/僚机 AI），并确认开启**「启用战斗 AI」**后已点击**「保存设置」**（约 2 秒内自动生效）。
- **排查卡墙或异常决策：** 打开左下角**「开发者选项」**，开启**「记录 AI 决策诊断日志」**（`LogDecisions`）保存并重启客户端，查看 `sdgo/logs/sdgo.log`。日常游玩请关闭各类开发诊断审计开关。

## 技术细节

### 客户端 `config.ini` 参数（`sdgo/mods/battle_ai/config.ini`）

默认值见 `config.example.ini` 的 `[settings]` 段。除上述 4 项用户设置外，其余参数在打开**「开发者选项」**后可见（其中 `DecisionMs`、`ReactionMs`、`AttackIntervalMs`、`BurstMs`、`BurstPauseMs`、`TargetHoldMs`、`WeaponHoldMs`、`AimAssist`、`ProjectileLead`、`RangedMinDistance` 与 `TacticCooldownMs` 这 11 项为历史兼容项，在当前版本中已由程序固定值接管，修改不再生效）：

| 键名 | 默认值 | 含义 |
|---|---|---|
| `Enabled` | `1` | 是否启用增强战斗 AI（`0` 交还原版控制，支持热加载，保存后约 2 秒内自动生效） |
| `AutoTransform` | `1` | Medium / Hard 自动选择战斗形态（支持热加载） |
| `Difficulty` | `Medium` | 房名未指定时的默认难度（`Easy` / `Medium` / `Hard`，支持热加载，保存后约 2 秒内自动生效） |
| `MediumAttackIntervalMs` | `600` | 仅 Medium：新普通攻击起手最短间隔毫秒数（`0`–`2000`，支持热加载；Hard 忽略） |
| `DecisionMs` / `ReactionMs` / `AttackIntervalMs` | `0` | Medium / Hard 强制为 `0`（取消人为思考与间隔延迟） |
| `BurstMs` / `BurstPauseMs` | `0` | Medium / Hard 强制为 `0`（取消人为爆发停顿） |
| `TargetHoldMs` / `WeaponHoldMs` | `0` | Medium / Hard 强制为 `0`（实时重评目标与武器；已开始的原生动作保留控制权） |
| `FarTargetSlack` / `FarTargetRatioPercent` | `900` / `200` | 防止极远残血敌人把近距离交战中的 AI 引走（`FarTargetRatioPercent` 范围 `100`–`1000`） |
| `AirStrafe` / `StrafeSwitchMs` / `StrafeDistance` | `1` / `450` / `400` | 空中/远程横移开关、换向间隔（毫秒）与横移距离 |
| `JumpMs` / `JumpCooldownMs` / `BoostReservePercent` | `600` / `1500` / `20` | 跳跃持续时间、冷却时间与保留推进燃料百分比 |
| `ThreatMemoryMs` / `TargetMemoryMs` / `PatrolMs` | `1600` / `2500` / `1600` | 威胁记忆、最后可见目标记忆与无目标巡逻间隔（毫秒） |
| `AimAssist` / `ProjectileLead` / `MaxLeadMs` | `1` / `1` / `3000` | 原生枪口射线修正与物理/学习弹速提前量上限（Medium / Hard 强制锁定 `AimAssist=1` 和 `ProjectileLead=1`） |
| `RepathMs` / `StuckMs` / `ProgressDistance` / `ArrivalDistance` | `700` / `1400` / `30` / `100` | 重新寻路间隔、停滞判定时长、水平进展阈值与到达半径 |
| `RecoveryDistance` / `RecoveryMs` / `RecoveryCooldownMs` | `350` / `650` / `1000` | 脱困步行距离、时长与冷却时间 |
| `SwingCancelChance` / `CoverChance` | `80` / `90` | Hard 每次近战起手甩刀 / 掩体探头概率（%） |
| `CoverSearchMs` / `CoverTimeoutMs` | `1600` / `2200` | Hard 寻找掩体间隔与探头超时（毫秒） |
| `OrbwalkStep` / `OrbwalkMs` / `FlankMs` | `120` / `180` / `750` | Hard 走 A 短步距离、时长与绕后窗口（毫秒） |
| `RangedMinDistance` / `TacticCooldownMs` | `450` / `0` | 兼容保留的远程最小距离与战术冷却（Medium+ 强制 `0`） |
| `LogDecisions` | `0` | 开发诊断：按速率限制记录决策变化原因（含 `Medium ordinary attack pacing observed`） |
| `GeometryBoundsAudit` | `0` | 开发诊断（碰撞盒筛选原生校验）：对已筛除候选继续执行原生碰撞校验，日常与性能测试请保持 `0` |
| `TerrainRayAudit` | `0` | 开发诊断（地形射线原生对照审计）：逐条对照索引射线与原生遍历，复杂地图开销较高，日常请保持 `0` |

### 状态机、视线射线、碰撞与目标搜索内部机制

- **存活判定与逐目标视线：** 敌人存活状态取自原生机体生命周期（存活但 HP 读数为 0 的目标仍可被锁定，真实死亡/倒地/起身保护照常生效）。视线检测使用本客户端纯碰撞原语逐目标计算，不复用旧 AI 的两秒共享缓存，也不调用会改动移动/仇恨的“射击测试”。持刀或必杀以碰撞中心为起点，已绑定枪械使用原生枪口射线。
- **寻路、地形与防坠落：** 无原生路点的对战地图按已加载地形、静态碰撞体和机体碰撞球、双线性高度图与根节点法线规划路线，并沿整段体积检查 `DeathZone`。可破坏地板塌陷且机器人开始向 `DeathZone` 下落时，会用剩余推进尝试飞向附近有支撑的落脚点；路线也可主动选择地图推进装置（三维推进期间由原生控制，落地后重规划）。
- **换形态与原生动作所有权：** `AutoTransform` 最多每 500 毫秒重试一次变形请求，换形态后至少保持 1 秒，并等待原生动画与回复完成后再读取新形态 0-based 武器槽。Medium 的 `MediumAttackIntervalMs` 仅在原生中立状态调节新起手请求，不影响蓄力、光束、连段与必杀。服务器确认的零伤害近战必杀即使动画先结束也可在 SP 更新后由原生收尾器正常结束。
- **Easy 目标搜索兼容修复：** Easy 或未启用增强控制器时，原生 `CAINormalGameMode::LockTarget` 存在 `1..playerCount` 与 `1001+` 对象编号及 team 1 仅搜 NPC 分支缺陷，由 `match_ai` 修复；详情见[对战 AI 目标兼容修复记录](battle-ai-target-selection.zh-CN.md)。
- **控制边界与安全：** 仅接管本机负责模拟且处于保留 NPC 编号范围内的战斗机器人（远端副本、真人、任务敌人与 Boss 均保持原生控制）。每次观察按对象 ID 实时解析当前对象，内存可读性缓存不跨决策保留。
- **纯 C++ 战术决策引擎（`0.5.0+` / `0.6.0`）：** Medium 与 Hard 难度机器人完全运行在原生 C++ 策略核心（`policy_engine.h`）上，彻底移除旧版 Lua 5.0 回退分支并在启动阶段对必要原生符号执行严格失败检查。包含三职业定位与动态射程（`Marksman`/`Skirmisher`/`Brawler`）、语义化选武、基于真实气槽的滞回推进管理、转向重置速度追踪与周期反折预判、落地硬直反打、格斗游戏级近战立回与滞回形态切换，并在 `0.6.0` 新增第三批核心系统：128 槽实时敌方投射物射线闪避（`native_projectiles.h`）、16 槽小队协同（`squad_coordinator.h`：含救援真人队友的 `Rescue` 解围、孤立敌人双向包抄 `Pincer`、`Pursuer`/`Support`、260u 防撞站位与 `CoverRecovery` 起身压制）、远程/中距离反突脸与倒地拉扯（`counter_rush.h`）、基于合法原生跳跃与碰撞的占高点攀爬/防悬崖下坠/防空斩闪避及 `0.86` 上半身抬高视线检测（`aerial_planner.h`）、小队开局分路巡逻/防原地绕圈/12 方位通道探索/高血可破坏物绕行（`macro_routing.h`）、严格按 `kAcePilotBit` 启用的 Ace 人格与剪刀石头布属性克制权重（`ace_tactics.h`），以及高体形任务目标垂直瞄准钳位与无敌空闲 V 字编队回位（`mission_tactics.h`）。相关战术思路参考 B 站作者 [孤独的厨二](https://space.bilibili.com/17327084) 的设计，并按联机原生状态机约束独立重写。

### 手动安装与开发测试命令

支持程序：客户端 `GOnline-54BE1568-00C97000`，服务端 `BattleServer-548A891D-0046C000`。手动安装前先停止目标进程：

```powershell
./tools/install_battle_ai.ps1 -GameDir D:/Games/SDGO -Source ./build/stage/Release/client
./tools/install_battle_ai.ps1 -GameDir D:/Servers/BattleServer1 -Side Server -Source ./build/stage/Release/server
```

`-FrameworkOnly` 用于更新不含原版 EXE 的 Manager 框架模板；`-PvpCombatOnly` 仅更新客户端的 `battle_ai` 与 `match_ai`。构建 `battle_ai.dll` 与核心 C++ 策略单测（如 `battle_ai_tactics_offline`、`battle_ai_batch3_offline`、`battle_ai_policy_offline`）已不再需要 Lua 5.0.3；仅当额外运行旧版 Lua 仿真测试目标时才需传入 `-DSDGO_LUA50_SOURCE=...`：

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A Win32
cmake --build build --config Release --parallel 2
./tests/battle_ai_test.ps1 -GameExe D:/Games/SDGO/GOnline.exe -ServerExe D:/Servers/BattleServer1/BattleServer.exe -AgentExe D:/Servers/AgentServer1/AgentServer.exe
./tests/battle_ai_install_test.ps1 -GameExe D:/Games/SDGO/GOnline.exe -ServerExe D:/Servers/BattleServer1/BattleServer.exe
```

`tools/prepare_battle_ai_sandbox.ps1 -ClientDir D:/Games/SDGO` 可在 `build/battle_ai_sandbox/client` 生成清除登录状态的测试客户端副本。
