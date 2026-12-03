# 新账号默认配置

[English](new-account-profile.md) · [返回功能目录](../README.zh-CN.md)

`WorldServer` 服务端修复，默认启用。原服注册新账号会赠送 `9,999,999` GP 和点券，首次建档又会把军衔写成 `15/1`。启用本 Mod 后，新玩家默认以 **5,000 GP、0 点券、下士 1 阶（5/1）** 起步，首次建档时服务器自动赠送的机体**最多保留 1 台**。玩家客户端无需安装任何插件。

## 在 Manager 中设置

1. 打开 SDGO Mod Manager，在「游戏功能」顶部「当前目录」中选择你的 `WorldServer` 目录，确认**「新账号默认配置」**开关处于开启状态。
2. 点击「新账号默认配置」卡片上的**「设置」**，调整初始数值：

| Manager 标签 | 默认值 | 界面允许范围 | 说明 |
| --- | --- | --- | --- |
| **初始 GB** | `5000` | `0..2147483647` | 新账号初始 GP |
| **初始 MB** | `0` | `0..2147483647` | 新账号初始点券 |
| **初始军衔** | `5` | `1..15` | 初始军衔（服务端 `tbl_Levelname` 必须有对应行） |
| **初始军衔子等级** | `1` | `1..5` | 初始军衔子等级 |
| **初始机体数量上限** | `1` | `0..64` | 首次建档时保留的自动赠送机体数量 |

3. 点击底部保存栏的**「保存设置」**，然后**重启 `WorldServer`** 使新的 `config.ini` 生效。

### 示例：配置普通起步服

如果希望新玩家以列兵（`1/1`）、`10,000` GP、`0` 点券起步，并且不保留首次建档自动批量送出的机体（只通过原版选机流程领初始机）：

1. 将「初始 GB」设为 `10000`、「初始 MB」设为 `0`、「初始军衔」设为 `1`、「初始军衔子等级」设为 `1`、「初始机体数量上限」设为 `0`。
2. 点击**「保存设置」**并重启 `WorldServer`。
3. 注册一个测试账号登录，核对货币、军衔和机库数量。

注意：**「初始机体数量上限」**（`InitialUnitLimit`）**不是**玩家的总机库上限，它只限制首次建档过程中服务器自动插入的赠送机体数量（例如部分服务端开启了 `sp_InsertUserUnitAll*` 自动送 100 台时，设为 `1` 仅保留 1 台，设为 `0` 全部不保留）。后续购买、扭蛋与活动奖励不受任何影响。

## 生效范围与行为

- **新账号与首次建档**：新注册账号按设定发放初始资金；首次创建角色时按设定写入军衔、对应 `tbl_Levelname` 经验与资金（也覆盖以前注册但从未建档的账号）。
- **老角色不受影响**：已有角色的货币、经验、军衔、机体和奖励完全保持原样。
- **保留原生开局与回滚保护**：原生初始道具、技能与副官保留；若数据库会话不可用或创建出错，事务整体回滚，绝不会退回原服 `9,999,999` 默认值。
- **停用方式**：在 Manager 关闭「新账号默认配置」开关并重启 `WorldServer`，之后的新账号即恢复原服规则，已有角色保持现状。

## 技术细节

### 独立安装与日志核对

在每个负责新建角色的 `WorldServer` 实例安装（Battle、Agent、Store 服务端和玩家客户端不需要）。停止 `WorldServer` 后在解压目录执行并重启：

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File install_server.ps1 -ServerRoot D:\Server\WorldServer -Role World
```

启动后检查 `sdgo/logs/sdgo.log` 是否输出 `new-account defaults active: ...`。配置保存在 `sdgo/mods/new_account_profile/config.ini`（键为 `InitialGP`、`InitialCash`、`RankNumber`、`RankStep`、`InitialUnitLimit`；手动编辑 `config.ini` 时 `RankNumber` 可填 `0..20`）。注意 `install_server.ps1 -Uninstall` 会卸载整个服务端框架而非单个 Mod。

### Hook 符号、OLE DB 事务与库结构

- **支持宿主**：`WorldServer-548A86E3-0010C000`。
- **Hook 符号**：`starter.login`、`starter.login_layout`、`starter.profile`、`starter.profile_layout` 与 `starter.connection_command`。
- **事务机制**：模块仅从本地 `WorldServer.ini` 读取 `[DB StoreBilling] DBName`（不读密码；Common、Game、Billing 需与原服一样位于同一 SQL 实例）。它在借用的服务端 OLE DB 会话上开启事务，包裹已核对的注册和首次建档调用，按最早机库槽位和机体 ID 裁剪 `sp_InsertUserUnitAll*` 等自动赠送行并在同一事务内刷新计数与出击机体引用，提交后才发布结果；并发建档会在锁内复检。

### 开发测试

运行 `ctest -R new_account_policy_test` 检查策略单测；端到端 SQL 测试请使用独立的本机原生 SQL Server 测试实例（切勿使用正式服数据），运行 `tests/run_new_account_sql_test.py` 并指定测试凭据与 `--out build/starter-sql-check`。
