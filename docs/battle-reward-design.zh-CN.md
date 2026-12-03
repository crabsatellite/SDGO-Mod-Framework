# 战斗奖励：规则与原生结算

[English](battle-reward-design.md) · [部署与教程](battle-rewards.zh-CN.md) · [MB 轻度养成](solo-mb-progression.zh-CN.md)

`battle_rewards` 的完整一倍数值表、计算公式与补偿规则（GB 对应原生 `f_GP`，MB 对应原生 `f_GC`）。

## 统一公式

```text
最终 GB / MB = 向下取整一次(
    一倍奖励 × 基础倍率 × 活动倍率 × 真人倍率 × 有效参战时间系数
)

对战一倍奖励 = 胜负保底 + 封顶后的个人贡献 + 对战 MVP 奖励
任务一倍奖励 = min((通关/失败保底 + 封顶后的任务贡献) × 难度系数, 任务一倍总额上限)
```

- **有效真人人数**：按全房间唯一、有效的真人账号数计算（不分敌我），AI 和观战者不计数。在 **`战斗奖励`** 中启用自定义 1–12 人倍率表时优先使用自定义表，否则按 `1.1^(有效真人数−1)` 计算。
- **有效参战时长**：默认 180 秒达到完整倍率，低于 30 秒不计奖（仍优先服从游戏原生短局/退出资格检查）。0 击杀只要有效参战仍保留胜负保底。
- **固定奖励**：日周里程碑与聚会补给属于独立固定奖励，不乘基础、活动或人数倍率。

| 真人数 | 默认真人系数 | 基础十倍＋双倍的总系数 |
| --- | ---: | ---: |
| 1 | `1` | `20` |
| 2 | `1.1` | `22` |
| 3 | `1.21` | `24.2` |
| 4 | `1.331` | `26.62` |
| 8 | `1.9487171` | `38.974342` |
| 12 | `2.85311670611` | `57.0623341222` |

## 默认一倍数值表

以下为 `owner/rewards/policy.example.json` 中的默认初始值，服主均可在 Manager 中调整。

### 对战（含带 AI 对战）

| 项目 | GB（一倍） | MB（一倍） |
| --- | ---: | ---: |
| 胜利保底 | `500` | `2` |
| 失败保底 | `300` | `1` |
| 平局保底 | `400` | `1.5` |
| 每次有效击杀 | `60` | `0.2` |
| 每次助攻（单命 ≥10% 有效 HP 损失） | `20` | `0.1` |
| 每 1,000 有效伤害 | `15` | `0.1` |
| 个人贡献合计上限 | `400` | `2` |
| 对战 MVP 额外奖励（上限之外） | `200` | `6` |

### 任务（PvE）

| 项目 | GB（一倍） | MB（一倍） |
| --- | ---: | ---: |
| 通关保底 | `100` | `0` |
| 失败保底 | `35` | `0` |
| 每个小怪击杀 | `2` | `0` |
| 每个 Boss 个人贡献折算（按有效伤害比例） | `45` | `0.5` |
| 每 1,000 有效伤害 | `1` | `0` |
| 任务贡献合计上限 | `150` | `1.5` |
| 应用难度后一倍总额上限 | `300` | `2` |

- **任务难度**：普通 `×1`、困难 `×1.25`、专家 `×1.5`。任务不领取对战 MVP 奖励。
- **Boss 贡献**：按实际 HP 损失比例分配而非只奖最后一击（两个 Boss 各打一半合计为 `1`）。同一 Boss 全队折算总和不超过 `1`，个人折算不超过本局击破 Boss 数。

## 同条件示例（3 分钟、4 名真人、基础 10×、双倍 2×）

全程采用精确有理数运算，只在最后向下取整一次（总倍率 `26.62×`）：

| 场景 | 一倍 GB / MB | 最终 GB / MB |
| --- | ---: | ---: |
| 普通任务：15 小怪、1 Boss 贡献、8,000 伤害 | `183 / 0.5` | `4,871 / 13` |
| 对战失败：2 击杀、6,000 伤害 | `510 / 2` | `13,576 / 53` |
| 对战胜利：3 击杀、8,000 伤害 | `800 / 3.4` | `21,296 / 90` |
| 同上且为 MVP | `1,000 / 9.4` | `26,620 / 250` |

## 技术细节

### 结算契约与原生边界

- **采集与快照**：BattleServer 原生采集器收集胜负、战绩、MVP 与唯一真人账号，全场玩家共用一份冻结的策略/活动快照（`model.preview_match` 仅供离线验算与面板预览，不接受 HTTP 上报发钱）。
- **双倍与旧表边界**：`daily_rewards` 只提供 `1` 或 `2` 的活动系数并乘一次；新的一倍表独立定义金额，不基于 `tbl_TeamExp`、`tbl_GridExp` 或 `Server_Event_ExpMultiplier.sql` 放大后的旧表再乘。
- **原生读取与 16 位上限**：普通任务模式 5/8/10 从 `BattlePilot+0x1CEC -> NpcData[0]` 按 `(MissionID, NpcDataID)` 匹配 Boss 表（不以 `BattleUnit+0` 作依据）；`objective` 字段当前置零不计奖。原生 GB 字段为 16 位（最大 `65,535`），默认规则在 12 名真人＋双倍时段下极端单笔为 `62,768` GB，因此安全基础倍率上限为 `10.440894`，超限会拒绝加载而不会静默截断。

### GB 补偿计划

`tools/recover_battle_reward_gb.py` 读取私有 JSON 计划，字段如下：

| 字段 | 含义 |
| --- | --- |
| `schema_version`、`method` | 分别为 `1` 和 `healthy_average_gb` |
| `expected_scope` | 所选钱包 `SdgoBattleRewardWalletMeta` 中的小写 `ScopeId` |
| `expected_data_root` | 包含 StoreBilling 全部数据文件的绝对目录 |
| `samples` | 匹配 `SdgoBattleRewardMbReceipt` 的正常样本（`source`、`event_multiplier`、`match_id`、`plan_hash`） |
| `sources` | 受影响入账（`source`、`event_multiplier`） |
| `entries` | `owner.rewards.gb_recovery.build_entries(samples, sources)` 的计算结果 |

每个 `source` 须包含 `account`、`gb`、`after`、`local_time`、`table`（仅限战斗入账 `f_from=2`、`f_etc=1`）。执行时写入 `SdgoBattleRewardGbRecovery` 收据，并以原因码 `31603` 调用未改动的 `sp_PocketGP_IO` 补差。

### 复现

```powershell
python -m unittest discover -s tests -p "test_battle_reward_model.py" -v
python -B -m unittest discover -s tests -p "test_battle_reward_http.py" -v
python -B -m unittest discover -s tests -p test_reward_gb_recovery.py -v
```

在隔离测试库中验证原生入账、重放与回滚：

```powershell
python tests/run_reward_gb_recovery_sql.py --test-root <测试副本目录> --server-ini <测试INI> --account <空闲测试账号>
```
