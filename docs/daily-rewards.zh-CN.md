# 每日双倍奖励

[English](daily-rewards.md) · [返回功能目录](../README.zh-CN.md) · [战斗贡献奖励](battle-rewards.zh-CN.md)

`daily_rewards` 是对战服务端 Mod。启用后，每天按 **BattleServer 所在机器的本地时间**，在指定时段内（默认 **18:00（含）至 22:00（不含）**）将正常战斗结算的 **G 币（GB）、驾驶员经验 / 军衔星数、机体经验** 翻倍。

- **配置对象**：仅由服主在服务端配置。玩家无需安装客户端 Mod，也无需修改电脑时间或使用特殊启动器。
- **时段判定**：按生成该玩家最终结算的时刻判断，不以开局时间或玩家本机时钟为准。

## 在 SDGO Mod Manager 中配置

1. 关闭准备配置的对战服务端（BattleServer）。
2. 打开 **SDGO Mod Manager**，选择对应的 BattleServer，找到 **「每日双倍奖励 · 对战服务端」** 卡片。
3. 确认功能已开启，按需要填写：
   - **「双倍开始时间（24 小时制 HH:MM，如 18:00）」**——默认 `18:00`
   - **「双倍结束时间（24 小时制 HH:MM，如 22:00）」**——默认 `22:00`
4. 保存设置，并重启所有已配置的 BattleServer。

每日切换时段由结算时钟自动判断，无需定时重启服务器。如果多台 BattleServer 分布在不同机器上，请保持各机器系统时区和时钟一致。

### 时段写法示例

时间严格使用 24 小时制 `HH:MM` 格式，支持跨午夜时段。

| **「双倍开始时间（24 小时制 HH:MM，如 18:00）」** | **「双倍结束时间（24 小时制 HH:MM，如 22:00）」** | 实际生效时段（服务端本地时间） | 说明 |
| --- | --- | --- | --- |
| `18:00` | `22:00` | 18:00:00 – 21:59:59 | 默认晚间时段（4 小时） |
| `22:00` | `02:00` | 22:00:00 – 23:59:59 与 00:00:00 – 01:59:59 | 跨午夜时段 |
| `00:00` | `23:59` | 00:00:00 – 23:58:59 | 近全天时段（23 小时 59 分钟） |
| `18:00` | `18:00` | **拒绝加载** | 开始与结束时间相同不会解释为全天，Mod 会拒绝安装挂钩 |

## 覆盖范围与联动规则

- **覆盖路径**：覆盖当前结算分发器的全部十条原生路径（个人房、普通团队、Tag、死亡/Grid、队长、原生 AI/战舰、模式 13/14、任务模式 5/8/10）。原生不发奖的情况仍不发奖。
- **不翻倍项**：修理费、能量消耗、胜负、评级、竞技分、随机掉落、额外任务/成就奖励、充值、商城购买、赠送与 GM 发币。
- **与[战斗贡献奖励](battle-rewards.zh-CN.md)联动**：原生活动、道具等加成先按游戏自身规则计算，本 Mod 再对原先的最终收益应用一次 ×2 并把差额并入原生“活动奖励”明细。若同时启用了 `battle_rewards`，后者会在本 Mod 之后按贡献规则重算 GB，并将本 Mod 的 `1×` 或 `2×` 时段系数统一应用于 GB 和 MB（避免重复翻倍），驾驶员与机体经验仍由本 Mod 翻倍。`battle_rewards` 会在整场共享结算快照中冻结时段系数，跨边界场次以该组件的快照规则为准。仅安装 `daily_rewards` 不会新增 MB 发放，也不需要部署钱包工作器。

## 验证、关闭与卸载

- **检查是否生效**：查看 `sdgo/logs/sdgo.log` 中是否出现 `loaded Daily double battle rewards` 以及日志打印的本地时间段。若想在默认时段外立即验证而又不改系统时钟，可临时设置包含当前服务器时间的时段，并在打开**「开发者选项」**后勾选 **「诊断日志」**，重启参与测试的 BattleServer；最初 32 次生效结算会记录前后对比数值（例如 `pilot EXP 100->200, G 200->400, unit EXP 300->600`）。测试完成后恢复原时段并关闭诊断日志。
- **关闭功能**：停止对应 BattleServer，在 Manager 中关闭「每日双倍奖励 · 对战服务端」，保存后再启动服务器。
- **仅移除此功能**：停止服务器后移走 `sdgo/mods/daily_rewards/`，保留公共框架和其他 Mod。通用安装器的 `-Uninstall` 会卸载整套框架。

## 技术细节

- **支持宿主**：`BattleServer-548A891D-0046C000`（SHA-256 `f74d16037fc8f4fe49a8041488aabd1948df1b1a9f2d125de9dad4a2347b63a4`）。随附的 2011 年旧 MAP 不适用于该 2014 年程序；经 Ghidra/REA 反汇编与原生 x86 解码确认，结算分发器位于 `0x0047E4A0`，十条最终结算汇合点均位于原生加成汇总之后、机体经验写入与数据库/客户端发包之前。
- **Hook ABI 与回滚**：使用框架追加的 `HookSite` API，通过已校验的 `site` 符号与独立特征码定位六个 EBP 相对参数位置（`battle.reward.final.*` 与 `battle.reward.layout.*` 各十项）。全部十组点位与布局必须同时校验通过；钩子采用队列注册，任一失败即整体回滚，不修补 EXE 文件也不改写原生全局活动倍率。站点跳板完整保留通用寄存器、算术/方向标志位、x87/SSE 状态、原生栈与 Win32 LastError。
- **饱和上限与配置文件**：单次结算字段为 16 位无符号整数，翻倍超过 `65535` 时饱和到该上限，防止回绕。配置保存在 `sdgo/mods/daily_rewards/config.ini` 的 `[settings]` 节（`StartTime=18:00`、`EndTime=22:00`、`Trace=0`）；存在 `config.ini` 时以其为准，不存在时回退清单默认值。起止时间相等或格式无效时在安装任何钩子前拒绝加载。
- **手工更新合并符号表**：手动更新包前请先备份现有框架、符号表与配置；更新包会保留其他 Mod 目录但替换同名包文件。若原有符号表含自定义 Mod 的额外条目，启动前需将其合并回对应主机符号表，保留本功能的 `battle.reward.final.*` 与 `battle.reward.layout.*` 各十项，遇同名冲突以实际 EXE 核对为准。
- **命令行安装与开发测试**：

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File install_server.ps1 -ServerRoot "D:\SDGO\Server" -Role Battle
cmake -S . -B build -A Win32
cmake --build build --config Release --parallel
build/Release/daily_rewards_policy_test.exe
powershell -NoProfile -ExecutionPolicy Bypass -File tests/daily_rewards_runtime_test.ps1
python tools/verify_symbols.py D:/SDGO/Server/BattleServer1/BattleServer.exe
```
