# 任务模式 AI 僚机

[English](coop-wingmen.md) · [返回功能目录](../README.zh-CN.md)

在任务模式中加入 AI 僚机与你并肩作战。僚机在任务开局时加入队伍，使用游戏原生的对战机器人 AI 参战，击破、受击与被击落均按正常参战者计算。

![任务 AI 僚机](coop-wingmen-demo.webp)

- **服主配置：** 在对战服务器的「任务 AI 队友 · 对战服务端」设置是否必须写 `!ai`、默认数量、任务总席位、默认等级和 `lv1`–`lv5` 机体池。
- **玩家与房主使用：** 房主在任务房名写入指令；客户端组件（`mission_ai`）随服主提供的客户端包或更新安装，玩家也可在「任务 AI 队友 · 客户端」调整敌人索敌行为。

| 组件 | 安装位置 | 作用 |
|---|---|---|
| `coop_ai` | 对战服务器 | 任务开局时把 AI 驾驶员加入房间席位 |
| `mission_ai` | 每个参战客户端 | 在任务中生成僚机、运行房主端 AI、让敌人可以锁定僚机 |

两端都必须安装；未装 `mission_ai` 的玩家客户端看不到僚机。若同时装有对战 AI（`pvp_ai` / `match_ai`），请确保使用同一框架版本的组件，二者共用任务生命周期联动。

## 使用方法

在任务房间标题里写指令，修改后从下一局开始生效：

| 房间标题 | 效果 |
|---|---|
| `!ai` | 用僚机补满空余玩家席位 |
| `!ai hard` | 用 Hard 难度僚机补满空位（需启用[战斗 AI](battle-ai.zh-CN.md)） |
| `!ai2` | 加入 2 个僚机（不超过空位） |
| `!ai3 lv4` | 加入 3 个 4 级池的僚机 |
| `!ai3 inf` | 加入 3 个无限复活的僚机 |
| `!ai3 player` | 加入 3 个按当前任务玩家生命额度复活的僚机（默认） |
| 没有 `!ai` | 不加僚机（除非关闭了**「仅带 !ai 的房间启用」**） |

### 任务规则说明

- **复活与失败判定：** 默认（`player`）共享当前任务的玩家生命额度；在 `!ai` 后加 `inf` 可让 AI 无限复活（原生复活等待时间照常生效，真人等待复活时 AI 也可继续复活）。但**只要所有真人耗尽原生生命数，任务就会立即判失败**，即使仍有 AI 存活；任务目标、保护对象和倒计时失败条件保留原版规则。
- **席位上限：** 总人数不超过**「任务总席位上限（1–4 名，含真人与 AI）」**（默认 `4`）：僚机数 = 任务总席位上限 − 真人数，写 `!aiN` 且小于空位时按 `N` 加入。
- **等级池（`lv1`–`lv5`）：** 未写 `lvN` 时使用**「默认 AI 等级（1–5，对应下方 1–5 级机体池）」**（默认 `2`）。默认机体池来自游戏自带的 AI 对战机器人：
  - `lv1`：力天使、主天使、能天使、剑装灾厄、炮装/剑装强袭、地狱死神、迅雷、贝尔加·基罗斯、帕拉斯·雅典娜。
  - `lv2`：勇者、蓝色决斗、空战强袭、维格纳·吉纳、高达（MC）、百式。
  - `lv3`：MA（瓦尔·瓦罗、大魔、精神感应高达、阿普萨拉斯 II）。
  - `lv4` / `lv5`：强袭自由、Z 高达（觉醒）、海盗 X3、沙漠、无限正义、炽天使、尊者、地狱死神（EW）、重武装（EW）、新吉翁号。
- **敌人索敌与过场传送：** 原版任务敌人只锁定真人，`mission_ai` 会让敌人在僚机比当前目标更近时改打僚机（也覆盖只搜索真人的近战敌人脚本）。关卡执行区域传送时，存活僚机跟随移动。启用[战斗 AI](battle-ai.zh-CN.md)后，本机控制的僚机可使用地图推进装置并在障碍物显隐后重新规划路线，并自动优先攻击任务关键目标、对大型 Boss/核心目标执行垂直瞄准钳位，在清场无敌或转场空闲期间围绕真人队友保持 V 字编队护航。

### 与长房名、随机机体组合

启用[长房名三端配套](room-titles.zh-CN.md)后，完整房名中的指令都能读取（最多 128 个字，中英文混合总长度不超过 512 字节 UTF-8），例如：`周末朋友任务房，慢慢打一起练习 !ai3 lv4 !rand`。搭配[每局随机机体](room-random.zh-CN.md)时，真人每局随机机体，AI 仍用自己的机体池。`lv4`、`inf`、`player` 请写在 `!ai` 后、`!rand` 前。未启用长房名时仍受原生 20 字节上限限制，详见[房名组合指令](room-commands.zh-CN.md)。

## Manager 设置方法

### 服务端（「任务 AI 队友 · 对战服务端」）

1. 打开 SDGO Mod Manager，选择对战服务器目录，进入左侧**「游戏功能」**。
2. 打开**「任务 AI 队友 · 对战服务端」**→**「设置」**，按需修改：
   - **「仅带 !ai 的房间启用」**：默认开启。关闭后，所有任务房间无需写 `!ai` 都会自动加僚机。
   - **「默认队友数量（0–3 名，0 = 仅按房名 !aiN 添加）」**：`0`–`3`（默认 `0`，未写具体人数时补满全部空位）。
   - **「任务总席位上限（1–4 名，含真人与 AI）」**：`1`–`4`（默认 `4`）。
   - **「默认 AI 等级（1–5，对应下方 1–5 级机体池）」**：`1`–`5`（默认 `2`），标题未写 `lvN` 时生效。
   - **「等级 1 机体池（逗号分隔 NPC 编号）」**–**「等级 5 机体池（逗号分隔 NPC 编号）」**：各等级对应的 NPC 编号列表。
3. 点击**「保存设置」**，并**重启对应的 BattleServer**。

> **服主常用方案——无需写 `!ai` 自动为每个任务补满僚机：**
> 在**「任务 AI 队友 · 对战服务端」**中关闭**「仅带 !ai 的房间启用」**，保持**「默认队友数量（0–3 名，0 = 仅按房名 !aiN 添加）」**为 `0`、**「任务总席位上限（1–4 名，含真人与 AI）」**为 `4`，点击**「保存设置」**后重启对战服务器。此后所有任务开局都会自动用 AI 僚机填满空位（例如 1 名真人自动配 3 个僚机，2 名真人配 2 个）；若房主想改用特定数量或规则，仍可在房名中写 `!ai2`、`!ai3 lv4 inf` 等指令覆盖默认配置。

### 客户端（「任务 AI 队友 · 客户端」）

1. 打开 SDGO Mod Manager，选择游戏客户端目录，进入左侧**「游戏功能」**。
2. 打开**「任务 AI 队友 · 客户端」**→**「设置」**：
   - **「敌人可以攻击 AI 队友」**：默认开启，允许任务敌人在僚机更近时切换攻击僚机。
   - **「敌人索敌距离（游戏距离单位，0–100000，默认 2500）」**：默认 `2500`，敌人会改打僚机的最远距离。
3. 点击**「保存设置」**。这两项均标注**「即时生效」**，**2 秒内生效**（任务中途修改也能生效）。

日志开关（服务端**「记录房间日志」**、客户端**「记录 AI 战斗日志」**）需点击左下角**「开发者选项」**后显示。

## 增加更多僚机机体

为 `lv1`–`lv5` 机体池扩充可出击玩家机体或自定义机体时（同时适用于任务僚机和对战 AI），建议优先使用**「AI 机体清单」**（见[AI 机体清单](ai-catalog.zh-CN.md)），直接在 Manager 生成并安装配套的客户端/服务端目录，无需手动修改数据库和加密 `.gdt` 表。

如果需要手动在数据库中注册独立 NPC 机器人，对战服务器仅识别 `tbl_NpcData` 中 `NpcDataID` 位于 **3604001–3607000** 的条目，且客户端 `0198` 表须有对应记录；具体 SQL 与二进制结构见下方[技术细节](#技术细节)。

## 排错

日志位于对战服务器或游戏目录下的 `sdgo/logs/sdgo.log`：

- **开启 `LogRoom=1` 仍没有 `coop_ai: mission start`：** 该对战服务器未加载 `coop_ai`，或房间不是任务模式。
- **`wingmen not requested`：** 开启了**「仅带 !ai 的房间启用」**但房名中没有 `!ai`。
- **`no NPC of LevelN is in the server's AI-NPC list`：** 该等级池里的编号在服务端数据库 `3604001–3607000` 范围内不存在。
- **客户端日志提示 `matching match_ai lifecycle bridge is required`：** 请从同一框架包安装配套的 `mission_ai` 和 `match_ai` 并重启游戏。
- **僚机死亡后不复活或消失：** 请同步更新服务端与客户端同一版本的 AI 组件并重启，再开新一局；`inf` 仅取消 AI 的复活次数限制。
- **房主看得到僚机但队友看不到 / 报 `creating NPC N failed`：** 队友客户端未安装 `mission_ai`，或其客户端 `0198` 表缺少编号 `N` 的 NPC 记录。

## 技术细节

### 配置文件键名与开发开关

数值保存在各自 `mod.ini` 的 `[settings]` 段（值后面不能带行内注释）：

- **`coop_ai`**（`sdgo/mods/coop_ai/mod.ini`，修改后需重启对战服务器）：`RequireRoomCommand`（`1`）、`DefaultCount`（`0`）、`SquadSize`（`4`）、`DefaultLevel`（`2`）、`Level1`..`Level5`，以及开发开关 `LogRoom`（`1`）。
- **`mission_ai`**（`sdgo/mods/mission_ai/mod.ini`，2 秒内热加载）：`EnemiesTargetWingmen`（`1`）、`EnemyAggroRange`（`2500`），以及开发开关 `LogCombat`（`0`，每 5 秒记录各僚机 HP 与目标）。

### 手动注册 NPC 机器人（`tbl_NpcData` 与 `.gdt` `0198` 表）

对战服务器启动时会将 `GOnlineGame.dbo.tbl_NpcData` 中 `NpcDataID` 处于 **3604001–3607000** 的行注册为 AI 机器人（原版数据库含 `3604001`–`3604030`），不在此名单的池编号会被跳过。手动添加需要三处匹配：

1. **服务器数据库：** 在 `GOnlineGame.dbo.tbl_NpcData` 新增一行（原版机器人使用专用 AI 机体 `3607001`–`3607030`）：

   ```sql
   INSERT INTO GOnlineGame.dbo.tbl_NpcData
     (NpcDataID, NpcName, UseUnitID, UseUnitHP, NpcPoint, ObjectHpUp, NpcType, AddUnitEXP,
      AddPoint, BossFlag, NpcUnitLevel, ItemBuffNumber, CreateUnitHp, DestroyUnitHp)
   SELECT 3604031, 'MY NEW BOT', UseUnitID, 16000, NpcPoint, ObjectHpUp, NpcType, AddUnitEXP,
          AddPoint, BossFlag, NpcUnitLevel, ItemBuffNumber, CreateUnitHp, DestroyUnitHp
   FROM GOnlineGame.dbo.tbl_NpcData WHERE NpcDataID = 3604001;
   ```

2. **客户端 NPC 记录：** 在加密 `GPackData` 的 `0198` 表（每行 598 字节）写入同编号记录，并在 `0199`、`0245` 表保证对应机体存在：

   | 偏移 | 字段 |
   |---|---|
   | `0x00` | NPC 数据 ID（`u32`），例如 `3604031` |
   | `0x05` | 显示名（UTF-16） |
   | `0x69` | 机体 ID（`u32`），例如 `3607001` |
   | `0x6D` | AI 脚本名（UTF-16），可选 `VSAI_Gunfighter_01`–`10`、`VSAI_Infighter_01`–`07`、`VSAI_Tanker_01`–`05`、`VSAI_Stoker_01`–`08` |
   | `0xE5` | HP（`u32`） |

3. **加入等级池：** 将编号写入对战服务器 `sdgo/mods/coop_ai/mod.ini` 的 `Level1`..`Level5` 并重启服务端。

<a id="how-it-works"></a>
### 实现原理与逆向细节

以下地址基于首选基址 `0x00400000`，符号名对应 `symbols/<host key>.ini`。

- **复用原生 AI 驾驶员：** 游戏在 AI 对战（模式 11，`0x004B79D0`）和 AI 战舰（模式 12，`0x004B88E0`）中已支持位 31 置 1 的 AI 驾驶员记录（来自 `battle.ai_npc_list`）。僚机复用这套原生结构，使命中、击破和死亡统计走原生战斗逻辑。
- **服务端（`coop_ai`）：** 合作任务为模式 5、8、10（`0x004B9BF0` 免除分队检查，客户端运行 `CMissionMode`）。在真人初始化（`0x004B6EB0`）后、`battle.start_notify`（`0x004B61E0`）前，`coop_ai` 读取大厅房间记录（经 `battle.lobby_proc` + `0x14` 查找，锁在 `+0x38`，标题长度/内容在 `+0x53`/`+0x54`），调用 `battle.build_ai_pilot`、`battle.pilot_reset`、`pilot_state_*`、`battle.setup_ai_pilot` 在 1 队生成僚机并由原广播发出。`inf` 仅对指定的僚机绕过原生任务复活额度检查；全部真人剩余生命归零时仍立即进入原生任务失败分支。
- **客户端（`mission_ai`）：** 原版 `CMissionMode::Init` 只生成真人而不生成 `room+0x3C`（每条 `0x344` 字节）中的 AI 记录。`mission_ai` 按 vtable 确认仅对普通 `CMissionMode` 生效（不动模式 11/12），并在其后复用 `CAINormalGameMode::Init`（`0x004049B3`）流程生成僚机（`um.find_start_point`、房主端 `mode.create_npc` / 其他端 `mode.create_remote_npc`、`um.set_player_info`、`um.add_ai_unit`、在 `unit+0x2B68` 写入服务端 ID，最后 `um.calculate_team`）。
- **生命周期、脚本与传送：** 僚机死亡后保留客户端登记对象，并通过 `include/sdgo/mission_ai_lifecycle.h` 与 `match_ai` 共用复活挂钩。`GetPlayer(1..n)` 与 `GetNumPlayer()` 仍只计真人。仅调用 `SearchLockOnlyPlayer` 的近战 `VSAI_*` 脚本在已登记僚机上会重定向到 `SearchLockPlayer`（仍遵守阵营、距离与视线判定）。`PlayerWarp` 会同步传送本机控制的存活僚机并清除旧攻击/移动请求。`mission_ai.lua` 每帧包装 `SearchLockPlayer`（`SDGO_Wingmen()` 返回僚机对象 ID），与 `mod.ini` 均支持 2 秒内热加载。
- **脚本测试：** `mods/mission_ai/test/sim_mission.lua` 使用模拟的游戏脚本 API 驱动 `mission_ai.lua`（见 [framework.md](framework.md#building-testing-packaging)）。
