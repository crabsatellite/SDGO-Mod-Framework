# 房名组合指令

[English](room-commands.md) · [返回功能目录](../README.zh-CN.md)

框架内多个玩法 Mod 共用同一套房名指令语法，可以在同一个房间标题里组合使用 AI 机器人、难度、机体池、每局随机机体和强化体系。各指令之间用空格分隔，英文大小写不敏感。

## 房名指令速查表

| 所属功能 | 指令 / 参数 | 作用 |
|---|---|---|
| **[对战 AI](pvp-ai.zh-CN.md)** | `!ai` 或 `!ai fill` | 双方按房间容量补满 AI（全房最多 8 人） |
| | `!aiN`（如 `!ai3`） | 增加 `N` 个敌方 AI（`!ai0` 不加 AI） |
| | `coop` / `versus` | `coop`：真人开局跟房主同队（默认只补对面）；`versus`：保留原生手选/随机分队（默认双方补位） |
| | `fill` / `enemy` / `eN` / `aN` / `e*` / `a*` | 指定精确 AI 数量（`eN` 敌方、`aN` 友方）或自动填空位（`*`）；`enemy` 等同于 `e* a0` |
| | `lv1`–`lv5` | 选择 NPC 机体池（`1`–`5`） |
| **[任务 AI 僚机](coop-wingmen.zh-CN.md)** | `!ai` / `!aiN` | 用僚机补满空余席位，或指定加入 `N` 个僚机 |
| | `lv1`–`lv5` | 选择 NPC 机体池（`1`–`5`） |
| | `player` / `inf` | `player`（默认）：共享玩家生命额度；`inf`：AI 无限复活（真人全灭仍立即失败） |
| **[战斗 AI 难度](battle-ai.zh-CN.md)** | `easy` / `medium` / `hard` | 在 `!ai` 参数段内指定 AI 难度（默认 `medium`：Lv12；`hard`：EX13；`easy`：原版 AI） |
| **[每局随机机体](room-random.zh-CN.md)** | `!rand` 或 `!random` | 每局开战时为每位真人从各自机库随机抽机或 10 点卡组 |
| **[强化体系切换](over-custom.zh-CN.md#按房间选择体系)** | `!oc` / `!g1` / `!g2` | 服务端设为按房间（`room`）模式时选择 OC（`!oc`）、G改 1.0（`!g1`）或 G改 2.0（`!g2`，默认）；同时写 `!oc` 与 `!g1` 时以 `!oc` 为准 |

## 短房名组合（原生 20 字节上限）

未启用长房名扩展时，房名最多 **20 字节**，适合使用紧凑组合：

| 房名示例 | 效果 |
|---|---|
| `!rand !ai` | 真人每局随机机体；AI 按当前模式默认规则补位 |
| `!rand !ai3` | 真人每局随机；PvP 加 3 个敌方 AI，任务加 3 个僚机 |
| `!ai3 inf !rand` | 任务：3 个无限复活僚机 + 真人每局随机 |
| `!ai3 player` | 任务：3 个按玩家生命额度复活的僚机 |
| `!ai e2 a1 lv4 !rand` | PvP：2 个敌人、1 个队友（4 级池）+ 真人每局随机（共 19 字节） |
| `!rand !ai e2 a1 lv4` | 与上一行相同（各 `!指令` 之间可互换顺序） |
| `!ai coop !rand` | PvP：真人自动同队、只补敌方 AI + 真人每局随机 |
| `!ai coop fill` | PvP：真人自动同队且双方补位（8 人房 3 名真人 → 4v4） |
| `!ai coop e4 a0` | PvP：真人自动同队，精确加 4 个敌人（3 名真人 → 3v4） |
| `!ai enemy !rand` | PvP：保留真人分队，剩余空位全补敌方 AI + 真人每局随机 |
| `!ai e5 a0 !rand` | PvP：精确加 5 个敌方 AI、不加 AI 队友 + 真人每局随机 |
| `!ai e2 a1 !g1` | PvP（`room` 模式）：2 敌 1 友，使用 G改 1.0 部件 |
| `!ai coop !oc` | PvP（`room` 模式）：真人同队打 AI，使用 OC 强化 |

## 长房名组合（最多 128 字）

在 SDGO Mod Manager 为三端启用[长房名](room-titles.zh-CN.md)——即客户端**「长房名 · 客户端」**（`room_titles`）、中继**「长房名 · Agent」**（`room_titles_agent`）与对战服**「长房名 · 对战服务端」**（`room_titles_server`）——并更新配套的 `coop_ai`、`pvp_ai`、`room_random` 和战斗 AI 组件后，完整房名（最多 **128 个字，中英文混合总长度不超过 512 字节 UTF-8**）中任意位置的指令都能读取：

| 场景 | 完整房名示例 | 生效规则 |
|---|---|---|
| 任务 | `周末朋友任务房，慢慢打一起练习 !ai3 lv4 !rand` | 3 个 4 级池僚机 + 真人每局随机 |
| 对战 | `朋友练习局，慢慢打欢迎新手 !ai e2 a1 lv4 !rand` | 2 敌 1 友（4 级池）+ 真人每局随机 |
| Hard + OC 对战 | `朋友高手练习局，一起来挑战 !ai e2 a1 lv4 hard !rand !oc` | 同上人数与机体池，Hard 战斗 AI + 随机机体 + OC 体系 |

长房名仅负责传输与服务端确认完整标题，对应的 AI、随机或强化功能仍需单独安装并启用。

## 语法规则与常见踩坑

- **`!ai` 参数必须放在下一个 `!指令` 之前：** `e2`、`a1`、`lv4`、`coop`、`inf`、`hard` 等参数只有在紧跟 `!ai` 之后、**下一个 `!指令` 之前**才归属 `!ai`（未知 `!指令` 也会截断参数段）。
  - 正确：**`!ai lv4 !rand`** 或 **`!ai e2 a1 hard !rand`**
  - 错误：**`!ai !rand lv4`**（`lv4` 被划给 `!rand`，不会改变 AI 机体池！）或 **`!ai !rand hard`**（不会开启 Hard 难度！）。
- **命令前后须有空格：** 与汉字或字母粘连的写法（如 `!aim`、`房间!ai3`、`!ai3x`、`!rand!ai3`）不会被识别。
- **重复命令以第一个为准：** 同一条 `!指令` 出现多次时只取第一个有效项。
- **勿混用互斥策略：** `coop` 与 `versus` 二选一；`fill`、`enemy` 与数字 `eN`/`aN` 不要混写。

## 技术细节

- **公共解析 C ABI：** core 在 `include/sdgo/sdgo_api.h` 提供 `FindRoomCommand`，SDK 提供 `include/sdgo/room_commands.h` 中的 `sdgo::room_commands::Find`（旧 core 缺少该字段时回退到完全一致的本地实现）。`SdgoRoomCommand` 只返回命令与参数的字节区间，不改写房名缓冲；通过 `SDGO_ROOM_COMMAND_ALLOW_COUNT` 开启数字后缀（如 `!ai3`）。原有 `HookSite` 布局保持不变，解析函数有界、无状态且线程安全。
- **长房名提供者：** 配套组件通过 `include/sdgo/room_titles.h` 向玩法 Mod 提供服务端已确认的完整标题；未启用三端长房名时回退读取原生 20 字节短标题。
- **多 Mod 共存与 `ai_catalog`：** 各服务端 Mod 分别挂钩各自入口（遵守 core 单所有者的 Hook 规则）。宿主若装有可选的 `ai_catalog`，更新后的 `pvp_ai` / `coop_ai` 直接读取其进程内提供的扩充机体池，不改动自身 `mod.ini`。
