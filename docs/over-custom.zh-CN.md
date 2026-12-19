# 三种强化体系，一个客户端

[English](over-custom.md) · [返回功能目录](../README.zh-CN.md) · [好友机体赠送](friend-unit-gift.zh-CN.md)

在同一个客户端内同时使用 **OC、G改 1.0 与 G改 2.0（现行改造部件）**。服主可以指定整服统一使用哪套体系，也可以让每个房间自行选择。

![同一客户端的 OC 页面与 G改 2.0／G改 1.0 切换](room-systems-demo.webp)

- **配置对象**：由服主在 **SDGO Mod Manager** 中设置服务端模式（需要时另放 G改 1.0 规则文件或成长覆盖表）；玩家直接在游戏内加点、挑战、搭配技能与切换房间体系。
- **数据隔离**：OC 档、G改 1.0 强化槽与 G改 2.0 改造部件各自保存在独立的数据表中，原生改造部件表不会被改写；切换模式或停用 Mod 后原有数据全部保留。

## 三种强化体系概览

每台机体都会拥有独立的 OC 档（包含推进力、耐久力、攻击力、防御力、机动力、必杀技的普通点与 Over 点、EX 技能以及消耗 GP 的洗点），并与原有的 G改 1.0、G改 2.0 强化槽共存。

| 模式（**「生效的强化体系」**） | 战斗中实际生效 | 发给客户端的机体记录 | OC 档状态 |
| --- | --- | --- | --- |
| `current`（默认） | 现行改造部件（G改 2.0，`UnitSkill_1..4`） | 保持原生，不作改动 | 仅保存，不生效 |
| `oc` | OC 加点增量与 EX 技能 | 在保留区写入 OC 数据，并隐藏四个改造部件槽 | 生效 |
| `room`（按房间选择） | `!oc` 房用 OC 与 EX；`!g1` 房用 G改 1.0 强化槽；其余 / `!g2` 房用 G改 2.0 | 保留区同时携带 OC 数据与 G改 1.0 槽位，原四个部件槽保持原样 | 在 `!oc` 房间生效 |

## 在 Manager 中配置服务端

1. **安装传输载体依赖**：OC 大厅指令借用好友赠送的认证通道传输。确保 **AgentServer** 与 **WorldServer** 都已安装 `friend_unit_gift_server`，客户端包含 `friend_unit_gift_client`；**「启用好友机体赠送」** 本身可以保持关闭。
2. **配置 World 服务端**：打开 **SDGO Mod Manager** → **「OC 六维强化 · World 服务端」**（`oc_custom_server`）：
   - 打开 **「启用 OC 六维强化」**。
   - 将 **「生效的强化体系」** 设为 `oc`（整服使用 OC）或 `room`（按房间选择 OC、G改 1.0 或 G改 2.0）。
   - 按需设置 **「达到 OC EX 的奖励道具」**（默认 `3240013` 即 **`EX能力修改器`**；设为 `0` 不发放奖励）。
   - 保存后重启所有 WorldServer；数据库表与机体成长映射会在启动或首个请求时自动建立。
3. **配置对战服务端**：在每台 BattleServer 上打开 **「OC 六维强化 · 对战服务端」**（`oc_custom_battle`），确认 **「启用 OC 对战属性」** 已开启，保存并重启 BattleServer。
4. **按需启用 G改 1.0**：若要在 `room` 模式下开放 G改 1.0，将规则文件 `g1_attributes.tsv` 放入 WorldServer 的 Mod 目录（`sdgo/mods/oc_custom_server/`）并重启 WorldServer（见 [G改 1.0 规则文件](#g改-10-规则文件)）。
5. **分发客户端**：确认 **「OC 六维强化 · 客户端」**（`oc_custom_client`）的 **「启用 OC 界面」** 为开启状态（默认开启），分发服主提供的客户端包或更新。服务器处于 `current` 模式时，客户端整备室完全保持原生。

## 玩家整备室与房间操作指南

### 经验值转换

在整备室打开 **经验值转换**。左侧列出当前出击机体的等级和经验。两个入口分别使用已有满罐和填充空罐。原有的单罐操作仍可使用。

升级页的两个经验罐入口随原生侧栏滑入。编辑时可用面板的关闭按钮或 Esc 返回，也可直接切换底部页签或点击右上角的「返回游戏」。预览中的用量和费用会在离开时清除，已经提交的操作按服务端回执结算。

- **批量使用经验罐** 可选升一级、升至普通上限 12 级，或用目标等级旁的加减按钮指定等级。系统按当前库存先选择超出目标经验最少的组合，再优先减少用罐数量。多出的经验留在升级后的经验条内。满罐不足时会显示缺口。
- **手动搭配** 可分别输入 200、1,000、1,500 和 5,000 点经验罐的数量，也可使用每行的加减按钮。核对用量、预计等级与剩余经验后再确认。限时机体和已达普通上限的机体无法再批量使用满罐。EX 仍按游戏活动规则开启。
- **填充空经验罐** 按整罐收费，1 G 币换 1 点经验。例如填满两罐 200 和一罐 1,000，需要 1,400 G 币。核对费用和余额后确认支付。满罐存入道具栏，稍后可给任意符合条件的机体使用。填罐不消耗 M 币、扭蛋币或储备经验。
- 选择 **返回修改** 可以调整数量。服务器会再次检查机体、余额、成长表和库存。数据发生变化时请核对新值后重新选择。

![经验罐选量、费用核对与升级预览](experience-cans-demo.webp)

服主先更新 World 服务端，再更新客户端。需要启用双方的 OC 模块和好友赠送传输模块。三个强化模式均可使用，旧服务端不显示这两个入口。升级门槛以服务端成长表为准。

### 整备室**「终极强化」**标签

将要强化的机体设为出击机体并进入 **`整备室`**。服务器处于 `oc` 或 `room` 模式时，标签栏会在 **`特殊扩张`** 之后出现 **`终极强化`** 标签，其余原生标签页与数据保持不变。

![工厂加点页显示的普通点和 OC 点余额](oc-remaining-points-demo.webp)

1. **查看点数余额**：加点页顶部 **`强化点数`** 按 `剩余普通点 + 剩余 OC 点` 显示（例如 `4+0`）。机体从 5 级起每级获得 1 点普通点，直到该机体的普通上限等级（6 至 8 级不等）。OC 等级在 9 级以前跟随机体原生等级。
2. **分配六维点数**：点击 **`推进力`**、**`耐久力`**、**`攻击力`**、**`防御力`**、**`机动力`** 或 **`必杀技`** 旁的加点箭头并确认。六维图中深绿色为基础属性，浅绿色为加上普通点后的部分，黄色为 Over 点增加的部分。普通点用完且 OC 等级达到 9 级以上时，箭头转为分配 Over 点。
3. **放置终极强化道具（`强化道具`）**：点击右侧 **`强化道具`** 可浏览账号持有的挑战道具（例如 `成功率+100%`、`等级保护`）。点击可用道具放入左侧 **`道具`** 栏（最多三种，每种一件），再点一次或点 **`移除`** 可取下。取消挑战不会消耗道具。点 **`六维图`** 返回雷达图，已选道具会保留。
4. **进行 **`终极强化挑战`**：** 当机体到达普通上限等级且经验条满时，左侧 **`终极强化挑战`** 按钮会点亮。点击打开挑战窗核对目标等级（`OVER CUSTOM1` 至 `OVER CUSTOM EX`）、失败规则和已勾选道具，点 **`开始`** 确认挑战。成功获得 Over 点；失败则 OC 等级退回普通上限（使用等级保护道具可保级）。机体原生等级与经验不变。
5. **选择 EX 技能（`Ex`）**：达到 `OVER CUSTOM EX` 后可在成功提示后选择八种 EX 技能之一，已到 EX 的机体也可直接点击加点页的 **`Ex`** 按钮更换。首次设置与更换都会消耗一个 **`EX能力修改器`**，不可重复选择当前已装备的技能；取消不扣道具，洗点保留已选 EX 技能。
6. **洗点还原**：点击加点窗底部长按钮——OC 等级 9 以下为 **`基本强化点数还原`**（洗普通点），9 级及以上为 **`终极强化还原`**（洗 Over 点），核对 GP 费用后确认清除。

![终极强化页面的原生滑入动效](oc-page-entry-demo.webp)

![OC EX 技能选择与已装备状态](oc-ex-selection-demo.webp)

### **`强化部件`**标签（`G改 2.0` 与 `G改 1.0`）

服务器在 `room` 模式下提供 G改 1.0 时，原生 **`强化部件`** 页面左侧下方会出现 **`G改 2.0`** 与 **`G改 1.0`** 切换按钮（当前体系带 `●` 标记，标题显示 **`强化部件 · G改 2.0`** 或 **`强化部件 · G改 1.0`**）：

![工厂切换 G改 2.0 和 G改 1.0 部件分类](oc-parts-switch-demo.webp)

- 点击 **`G改 1.0`** 即可在同一页面按服务端提供的 G改 1.0 分类编辑该机体的独立 4 槽位配装。
- 双击或拖动技能放入空槽（全槽位须同一类型、技能不重复、槽位 3–4 需 `Normal_MaxLv` 达到 3–4）。
- 点击 **`设置保存`** 保存配装，**`还原`** 放弃未保存修改，**`强化槽初始化`** 清空全部 G改 1.0 槽位（首次免费，后续按公式扣 GP，若出击操作员带初始化技能则免费）。
- G改 1.0 与 G改 2.0 数据完全独立，保存后下一场对应房间即可生效。

### **`机体信息`** 三栏展示页

在机体管理或房间中打开自己或他人出击机体的 **`机体信息`** 时，弹窗会扩展为三栏：左栏显示模型、基础资料与等级，中栏显示武器、基础技能与 G改 1.0 部件，右栏显示 OC 六维雷达（下方用原生 `I`–`IV` 图标标示普通点状态）与 G改 2.0 部件。

![同一台机体分配一个普通攻击点前后的六维图](oc-inspection-radar-demo.webp)

![完整机体信息页，左侧是机体资料，中间是武器、技能和 1.0 部件，右侧是六维图和 2.0 部件](oc-unit-information-demo.webp)

自己与其他玩家查看同一台机体时使用完全相同的服务端展示数据；未建立 OC 档的机体只展示基础属性与已有部件，不会创建档案。

## 按房间选择体系

将 **「生效的强化体系」** 设为 `room` 时，每个房间的房名决定本局战斗使用的强化体系：

| 房名指令 | 强化体系 | 战斗中生效内容 |
| --- | --- | --- |
| （无）或 `!g2` | G改 2.0 | 机体原改造部件（`UnitSkill_1..4`）；OC 加点与 EX 不生效 |
| `!oc` | OC | 对战端加上 OC 的 HP/攻击/防御/EX 攻击防御，本机客户端加上 OC 推进力/机动力/必杀技/其余 EX；改造部件不生效 |
| `!g1` | G改 1.0 | 用机体的 G改 1.0 强化槽替代改造部件；OC 加点与 EX 不生效；未装备 G改 1.0 技能时无部件加成 |

- **建房 **`体系`** 行**：普通对战与 AI 对战建房窗口小地图下方新增 **`体系`** 行，点击左右箭头在 **`G改 2.0`**、**`OC`**、**`G改 1.0`**（无 G改 1.0 规则时仅前两项）之间切换，自动在房名中添加或移除 `!oc` / `!g1`。
- **房名指令组合**：`!oc`、`!g1`、`!g2` 与 `!ai`、`!rand` 等[房名组合指令](room-commands.zh-CN.md)语法一致（以空格分隔；同时出现 `!oc` 与 `!g1` 时以 `!oc` 为准）。开启[长房名](room-titles.zh-CN.md)后指令可写在完整房名任意位置。
- **房间列表标记与房间标牌**：房间列表在房名前标出 **`【OC】`**、**`【G改1】`** 或 **`【G改2】`**；进入待机室后，房名下方青蓝色边框标牌为房主与成员统一显示 **`体系：OC`**、**`体系：G改 1.0`** 或 **`体系：G改 2.0`**。

![非房主视角下随机队伍开启和关闭时的体系标牌](oc-room-badge-demo.webp)

## 服主规则文件（可直接复制修改）

### G改 1.0 规则文件

在 WorldServer Mod 目录新建 `sdgo/mods/oc_custom_server/g1_attributes.tsv`（UTF-8 编码、制表符分隔、`#` 开头为注释），修改后重启 WorldServer：

```tsv
# category	<类型编号 0..11>	<类型名称（最多 14 字）>
# skill	<技能 ID 30001..31023>	<类型编号>	<分类>	<机体等级>	<用户等级>	<高级 0/1>	<初始化费用>
category	0	战斗型
category	1	机动型
skill	30001	0	0	1	1	0	1000
skill	30002	1	0	2	5	0	1500
```

- **规则约束**：类型编号从 `0` 起连续编号（最多 12 种）。技能 ID 须在 `30001`–`31023` 之间且同时存在于 `tbl_UnitCustomSkill` 与客户端技能表，每个技能只出现一次。
- **更新与容错**：修改文件后会在下次请求时更新 `sdgo_mod_g1_Rule`，已装备技能保留并继续生效（按新规则更换需先初始化）。文件格式有误时 World 日志会记录 `g1_attributes.tsv rejected` 及行号，G改 1.0 保持不可用，OC 与 G改 2.0 照常运行。

### 机体成长行

每台机体的 OC 单点成长来自 `tbl_CustomRev`（行号 `1010001`–`1010012`）。每次 WorldServer 启动时按以下优先级为每台机体确定成长行：

1. 成长覆盖文件 `oc_growth_overrides.tsv` 列出的机体 → 使用指定的 `CustomNumber`。
2. 原版 OC 目录收录的 472 台机体 → 使用原版成长行。
3. 其余机体 → 按等级公式 `1010000 + 机体等级 (1..4)`。

在 `sdgo/mods/oc_custom_server/oc_growth_overrides.tsv`（UTF-8、制表符分隔、`#` 注释、可选表头）中逐台覆写，修改后重启 WorldServer：

```tsv
UnitNumber	CustomNumber
15100	1010008
15210	1010010
```

- 从文件中删去机体（或删除文件）会在下次重启时恢复原版或公式成长行；已加点数保留并按新成长行重新折算。
- 不存在的机体或 `tbl_CustomRev` 行号会被跳过并计入 rejected；存在非数字、缺列或重复机体等格式错误时整份文件不生效并在 World 日志记录 `oc_growth_overrides.tsv rejected`。每次启动还会记录一条 `oc growth:` 汇总日志。

## 排错

| 现象 | 检查方法 |
| --- | --- |
| 整备室没有 **`终极强化`** 标签 | 确认 World 已开启 **`启用 OC 六维强化`**、**`生效的强化体系`** 为 `oc` 或 `room`（非 `current`），且 Agent/World 已装 `friend_unit_gift_server`、客户端已装 `friend_unit_gift_client`。检查 World 日志 `oc schema` 与客户端日志 `oc original windows`。 |
| 战斗属性没有生效 | 检查 BattleServer 日志 `oc applied uid=...`、`oc room system=...`，以及客户端日志 `oc mobility applied`、`oc room view keeps`。 |
| `room` 模式下房间使用了意外体系 | 房名指令须以空格与其他文字分隔（`!oc3`、`房间!oc` 不识别）。核对 BattleServer 日志 `oc room system=... title="..."` 与客户端日志 `oc room view system=...`。 |
| 建房 **`体系`** 行或 **`强化部件`** 页没有 **`G改 1.0`** | 确认 `sdgo/mods/oc_custom_server/g1_attributes.tsv` 存在且格式正确；查看 World 日志 `ready:` 或 `g1_attributes.tsv rejected`。 |
| 点击 **`G改 1.0`** 后类型栏仍是 G改 2.0 | 查看客户端日志 `g1 native:`；若当前正在保存、初始化或拖动，切换会在操作空闲后生效。 |
| **`终极强化挑战`** 按钮始终暗色 | 机体尚未达到普通上限等级、经验条未满，或已经达到 `OVER CUSTOM EX`。 |
| **`道具`** 格只有文字没有 3D 模型 | 检查客户端日志 `oc item model slot`，确认对应模型文件在客户端包内。 |
| 自己与他人看到的 **`机体信息`** 不一致 | 确认已等待服务端展示数据加载完成；通过 Manager 的 **`复制给 AI 配置 / 排查`** 或 **`发现 Bug，复制报告`** 附上双端与 World Mod 版本、查看入口和脱敏后的两侧截图。 |

## 技术细节

### 战斗计算与 EX 规则

- **服务端与客户端分工**：BattleServer 在 `FUN_004D6790` 之后通过 `oc_custom.battle_set_unit_stat`（`__stdcall`、`RET 0x1C`）按形态加上 HP（第一形态）、攻击、防御增量，并受限于 `oc_custom.battle_grade_caps`。推进力与机动力由本机客户端计算，`oc_custom.client_unit_derive_call` 与 `oc_custom.client_add_player` 在调用 `FUN_00675850` 前将增量写入本机机体的 `+0xB64`/`+0xB6A`（及恢复副本 `+0xD5C`/`+0xD5E`）。本机必杀伤害由三个客户端钩子（`oc_custom.special_melee_damage_store`、`oc_custom.special_ranged_scaled_base`、`oc_custom.special_packet_bonus`）将武器伤害（`+0x6C`）替换为 `min(伤害 + 增量, 7950)`，仅作用于本机玩家攻击状态机（设 `BattleSpecial=0` 可关闭）。
- **EX 技能数值与请求**：攻击与防御各增加形态基础值的 `trunc(base * 0.03f)`（float32 向零截断）再套用上限；客户端原生 EX 为机动/推进/移动 +3 级、横移 +7 级、锁定距离 +700、基础推进恢复量 +7（每帧 +7/60）。`ex_info`/`ex_set` 在同一事务中锁定归属、Mod 档与库存并扣除 `3240013`（兼容类型 9 与旧类型 5）。载体 flags 高四位传递 EX 编号至属性块 `+13` 字节，原生 mode 4 会清除本场 EX。

### 载体结构与通信协议

- **机体记录（`_UnitData`，0x99 字节）**：占用 `+21..+45` 的 25 字节保留区。版本 1 写入 `'O' 'C'`、flags（`1` = OC 模式、`2` = 已有档案、`4` = `carrier_room_rule`）、OC 等级、总点数、六个有符号 16 位增量、修订号与校验和；`oc` 模式下 World 发包钩子（`oc_custom.world_send`，覆盖 `0x8F2`/`0x9B4`/`0x699`/`0x5C1`）会清空 `+138` 四个改造部件槽。版本 2（`flag 8`、`carrier_g1_profile`）同时压缩保存四个相对于 `30000` 的 10 位 G改 1.0 技能偏移。
- **对战同步与部件切换**：保存成功后 `oc_custom.world_req_user_info` 向已分发对端重放 `0x5C1`，`oc_custom.world_req_battle_end_user` 修补 `0x4A9`（`+0x2B`）。BattleServer 的 `oc_custom.battle_loadout_normal`/`oc_custom.battle_loadout_deck` 与客户端 `oc_custom.client_battle_loadout_copy` 在技能构建前切换战斗机体 `+0x644` 中的四个临时部件槽，不改写账号记录。
- **大厅扩展指令（`0x1000..0x10FF`，经 `SdgoFriendUnitGiftRegisterExtensionV1` / `SdgoFriendUnitGiftClientExtensionSendV1`）**：`0x1000` 模式查询（`kModeFlagRoomRule`、`kModeFlagG1`）、`0x1001` 读档、`0x1002` 普通加点、`0x1003` Over 加点、`0x1004` 挑战、`0x1005` 洗点费用、`0x1006` 洗点、`0x1007` 当前可用挑战道具（最多 10 个）、`0x1008` 持有全部 OC 道具、`0x1009..0x100D` G改 1.0 规则分页/类型/配装/装备/初始化（`sdgo_mod_g1_Rule`、`sdgo_mod_g1_UserUnitSkill`、`sdgo_mod_g1_Set`、`sdgo_mod_g1_GetResetCost`）、`0x1010` 只读 `information`（`sdgo_mod_oc_UnitProfile` 只读查询，不调用 `EnsureProfile`），以及 `ex_info`/`ex_set`。

### 客户端界面与钩子

- **原生布局与文本**：复用 `uirs\0800.uir`（OC 页）、`uirs\0794.uir`（加点窗，上移 40 像素；`CustomIcon` 由 `oc_custom.client_multi3d_draw` 在 `FUN_00C6DEA0` 后绘制四层预变换六边形）、`uirs\0792.uir`（道具格，`0xA02` 事件，`gdrs\0117.gdt` 回退模型 `mdrs\2977.mod`/`mdrs\2952.mod`）、`uirs\0813.uir`（挑战窗）、`uirs\0819.uir`（确认框）、`sprs\8525-8528.spr`（`OverCustomBtn` 位于 37,250）、`sprs\8997..9003`（点亮等级图标）、`sprs\8486`（空槽底图）以及文本 ID `126262..127192`。
- **核心钩子**：`oc_custom.client_upgrade_init/update/callback/vtable`、`oc_custom.client_tab_menu_*`（`OverCustomRadio`、皮肤 `8467`、每格 125 px、选中上移 16 px）、`oc_custom.client_header_*`（`uirs\0804.uir`、`0x2342`）、`oc_custom.client_factory_*`（`uirs\0803.uir`）、`oc_custom.client_inventory_update`、`oc_custom.client_room_list_update`（`CServiceRoomList`）、`oc_custom.client_titlebar_update`（`OcRoomSystemStatic`，133×27 位于 `y=59`，`sprs\11448.spr`）、`oc_custom.client_make_room_event` / `oc_custom.client_make_room_ai_event`（`sprs\17915`–`17920`）。
- **G改 1.0 客户端**：重载 `CAttributeMgr`（`gdrs\0261.gdt`/`0263.gdt`、`uirs\1252..1254.uir`、技能文本 `gdrs\0234.gdt`），并将保存（`0x591`）与初始化（`0x867`）转发为 `0x100B` 与 `0x100C`。

### 自动化验证

- 离线契约测试：`game_test_room_switch_offline`、`oc_room_system_offline`。
- `tools\game_test.py prepare` 参数：`--room-switch`、`--oc-allocate`、`--oc-panel`、`--oc-challenge`、`--oc-special`、`--oc-room`、`--g1-room`，以及 `SDGO_TEST_THREE_MODE_VALIDATION=1`（`[native_effects]` 三模式 `g2`/`g1`/`oc` 校验）。
