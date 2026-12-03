# 战斗贡献奖励

[English](battle-rewards.md) · [完整规则与初始数值](battle-reward-design.zh-CN.md) · [MB 轻度养成](solo-mb-progression.zh-CN.md) · [返回功能目录](https://github.com/crabsatellite/SDGO-Mod-Framework/blob/master/README.zh-CN.md)

`battle_rewards` 接入 BattleServer 的原生最终结算，按胜负、击杀、有效伤害、助攻以及任务中的小怪击杀与 Boss 贡献计算 **GB 与 MB**，并为对战 MVP 发放额外 MB 奖励。

- **配置对象**：全部由服主在 **SDGO Mod Manager**（**`战斗奖励`**）中安装与调整。玩家沿用原客户端和启动器，无需安装客户端 Mod。
- **热更新**：基础倍率、完整规则 JSON、人数倍率、聚会奖励与日周目标保存后，对之后的新结算**直接生效，无需重启 BattleServer**。

## 核心公式与双倍时段联动

```text
最终 GB / MB = 向下取整一次(
    一倍基础和贡献奖励 × 服主基础倍率 × 双倍时段系数 × 真人人数倍率 × 有效参战时长系数
)
```

- **AI 对战与纯真人对战同档**：带 AI 的对战与纯真人对战按同一套对战档位计算。AI 和观战者不计入真人数，也不发放货币。
- **人数倍率**：默认按 `1.1^(有效真人数−1)` 计算（1 人 `1×`、2 人 `1.1×`、3 人 `1.21×`、4 人 `1.331×`），也可启用自定义的 1–12 名真人倍率表。
- **有效参战时长**：默认 180 秒达到完整时长系数（例如有效参战 45 秒为 `25%`，短局获得较少 GB 属正常现象）。默认低于 30 秒不计奖，且仍须通过游戏原生短局/退出资格检查；0 击杀只要有效参战仍保留胜负保底。
- **与[每日双倍奖励](https://github.com/crabsatellite/SDGO-Mod-Framework/blob/master/docs/daily-rewards.zh-CN.md)联动**：若 BattleServer 同时启用 `daily_rewards`，本 Mod 会在其后按独立的一倍规则重算 GB，并将 `1×` 或 `2×` 时段系数统一应用于 GB 和 MB（不会重复翻倍），驾驶员与机体经验仍由 `daily_rewards` 翻倍。完整一倍数值见[完整规则与初始数值](battle-reward-design.zh-CN.md)。
- **可选 MB 轻度养成**：见[MB 轻度养成](solo-mb-progression.zh-CN.md)（默认关闭，公共初始固定奖励为 **`100 / 400 / 1,000 MB`**）。

## 在 Manager 中安装与管理

1. 打开 **SDGO Mod Manager.exe**，展开 **`服主工具`** → **`战斗奖励`**。
2. 展开顶部**「第一步：设置配置文件与游戏／服务器路径」**（已配置时显示为**「工作目录与配置文件路径（点此修改）」**），分别填写**「奖励配置工作区目录（首次使用请填一个空文件夹）」**、**「对战服配置文件（BattleServer.ini）」**、**「要安装或更新的对战服务器目录」**（已停止的目标 BattleServer）以及**「已解压的官方框架包目录（安装／更新时使用）」**，点击 **`保存位置设置`**。
3. 点击 **`检查安装 / 更新`**，处理所有阻断项并确认目标 BattleServer 已关闭后，点击 **`按检查结果安装`**。
4. 在同一面板点击 **`启动钱包服务`**，随后按正常方式启动 BattleServer。
5. 等待顶部状态条变绿（确认 BattleServer 已加载相同版本配置且钱包服务心跳正常）。之后调整基础倍率点击 **`保存并发布配置`**，或修改完整 JSON 点击 **`保存并发布完整规则`**，新对局即刻生效，无需重启 BattleServer。

服务器运行期间请保持 Manager 开启，以便钱包工作器持续入账队列中的 MB 与聚会奖励。即使 Manager 短暂暂停或重启，BattleServer 仍会按冻结快照计算并把待发作业落盘，恢复同一工作区后会自动续传处理。更换目录或停机前可点击 **`停止钱包服务`**。详见[统一 Manager](mod-manager.zh-CN.md)。

## 实战示例：配置周末开黑聚会奖励

通过 **`人数倍率与周期聚会奖励`**，可以为组队开黑玩家提供固定货币补给（默认关闭，固定金额不乘基础、双倍或人数倍率）：

1. 在 Manager 的 **`战斗奖励`** 面板滚动到 **`人数倍率与周期聚会奖励`**。
2. 勾选 **`启用周期聚会奖励`**。
3. 填写 **`本人及计数真人的最低有效秒数`**（如 `180`）、**`周期时区（UTC 分钟偏移，北京时间填 480）`**（北京时间填 `480`），保持勾选 **`本人及计数真人必须有实际战斗贡献`**。
4. 点击 **`添加聚会规则（初始不发币）`**，按如下填写该条规则：
   - **`规则名称`**：`周末四人开黑补给`
   - **`启用本条规则`**：勾选
   - **`奖励周期`**：选择 **`每周首次`**（按配置时区每周一 `00:00` 重置）
   - **`最低真人数`**：`4`
   - **`固定 GB`** / **`固定 MB`**：例如 `10000` GB 与 `500` MB
   - 适用范围：勾选 **`适用于对战（含AI对战）`** 和/或 **`适用于任务`**
5. 点击 **`保存人数与聚会规则`**。

资格按账号独立判定且跨共用钱包的 BattleServer 去重：本周已领过的好友仍可带未领过的新朋友一起开黑，新朋友仍可领到自己的那份。

## 禁用、历史 GB 补偿与卸载

- **禁用**：关闭对应 BattleServer，在 Manager 中关闭 `battle_rewards` 开关，保存后再启动服务器。
- **历史 GB 补偿**：缺少完整战斗快照时，管理员可用相同 GB 规则下的正常样本按 `max(0, 目标值 − 已到账 GB)`（除以其活动倍率求平均后再乘受影响场次活动倍率、向下取整一次）做管理补偿，格式见[GB 补偿计划](battle-reward-design.zh-CN.md#gb-补偿计划)。

## 技术细节

- **入账与去重通路**：GB 写入原生基础奖励行并清零已被替代的旧 GB 加成行，保证动画与跳过结算总额一致。MB 与聚会补给进入持久队列（聚会奖励要求原生 v3 参战快照；旧 v1/v2 作业保留原规则），通过原生 `sp_PocketGC_IO` / `sp_PocketGP_IO` 事务写入并按 `(本局, 账号, 策略摘要)` / `(账号, 规则编号, 周期)` 去重，随后经 Agent 推送 `0x064B` 刷新在线余额（离线玩家在下次登录或查询商城时刷新）。
- **Mod 配置（`sdgo/mods/battle_rewards/config.ini`）**：`RuntimeDirectory`、`InstanceId`、`GpPolicy`（`replace` / `native`）、`Trace`（`0` / `1`）。
- **维护命令与开发测试**：

```powershell
python tools/recover_battle_reward_gb.py --plan "D:\SDGO-Owner\Recovery\gb-plan.json" --server-ini "D:\SDGO\Server\WorldServer\WorldServer.ini"
python tools/install_battle_rewards.py --battle-dir "D:\SDGO\Server\BattleServer1" --workspace "D:\SDGO-Owner\Rewards" --uninstall --apply
cmake -S . -B build -A Win32
cmake --build build --config Release --parallel
ctest --test-dir build -C Release --output-on-failure
```
