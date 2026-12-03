# 军衔回退修复

[English](rank-progression-fix.md) · [返回功能目录](../README.zh-CN.md)

防止 WorldServer 战斗结算错误降低角色军衔。玩家无需更新客户端。

| mod | 运行在 | 负责 |
|---|---|---|
| `rank_progression_fix` | WorldServer | 整个功能 |

## 修复了什么问题

原版服务端存储过程 `dbo.sp_SetBattleExp_V4` 与 `dbo.sp_SetGridBattleExp_V2` 在判断是否变更军衔时条件有误：只要经验对应军衔的子等级更高，就会覆盖更高的大军衔，例如 **15-1**（30,090 经验）在获得 20 经验后会掉回 **5-2**。

启用本修复后，战斗结算只会在军衔应提升时更新，不再出现大军衔倒退；经验、奖励、战斗次数、正常晋级、原生 15-5 与排名军衔限制及排行榜重算均保持原样。安装前已经掉落的军衔不会自动恢复。

## 安装与生效

停止目标 WorldServer，以 `World` 角色安装服务端包后正常启动：

```powershell
powershell -ExecutionPolicy Bypass -File .\install_server.ps1 -ServerRoot "D:\Server\WorldServer" -Role World
```

所有参与战斗结算的 WorldServer 都必须加载它（仅共用同一个数据库不够）。在 SDGO Mod Manager 的**「修复归档」**中显示为**「军衔回退修复」**，状态为**「自动生效」**，没有需要配置的参数。

Mod 只读取 WorldServer 配置中 `[DB Game]` 下的数据库名并复用服务端既有数据库会话，不读取密码；该数据库账号需要具备读取两个原生过程以及创建 Mod 自有 schema、状态表和存储过程的权限。

排查问题需要临时关闭时，点击**「显示开发信息」**，在**「修复归档」**中关闭其开关并重启 WorldServer 即可；Mod 留在数据库里的闲置 SQL 对象可安全保留。

## 日志与排错

| 日志 | 含义 |
|---|---|
| `rank progression routing installed ...` | 已加载，等待首次战斗结算 |
| `rank policy active for normal battle` / `Grid/Tag` | 该类结算已改走修正过程 |
| `rank policy unavailable; native command retained: ...` | 修正副本未准备就绪，本次回退使用原生过程 |
| `host INI needs [DB Game] DBName ...` | WorldServer INI 缺少数据库名，本 Mod 不启用 |

## 技术细节

在 `WorldServer-548A86E3-0010C000` 上，Mod 挂钩 `rank.execute`、`rank.execute_rows`、`rank.connection_layout`、`rank.command.battle` 与 `rank.command.grid`。首次遇到对应结算时，在自有 `sdgo_rank_progression_fix` schema 下基于当前原生定义生成修正副本（不改动 `dbo` 原过程），仅修正军衔比较条件：

```sql
IF(@UserLevelNumber < @newlevel OR
   (@UserLevelNumber = @newlevel AND @UserLevelStep < @NewLevelStep))
```

仅重定向两条精确匹配的原生命令字符串，并在调用结束后恢复命令描述指针。准备过程在应用锁与单个事务内校验归属、比较式版本、定义指纹和 SQL 选项，拒绝未知定义、外部同名 schema 或被改写的副本，且不会提交或回滚借用会话上已有的事务。

开发测试：`ctest` 运行离线 C++ 测试；`tests\rank_progression_db_test.ps1 -ServerIni "D:\Server\WorldServer\WorldServer.ini" -OriginalBackup "D:\Maintenance\original-rank-procedures.json" -BuildDir build` 使用两个原生过程定义的备份在隔离临时库中验证。
