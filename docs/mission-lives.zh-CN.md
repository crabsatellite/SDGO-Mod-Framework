# 原任务生命次数

[English](mission-lives.md)

服主可在 SDGO Mod Manager 为原任务的每个难度设置生命次数。规则以具体难度的 GameModeID 生效，具有多个难度的同一张地图可以各用不同数值。

![在 Manager 保存原任务某一难度的生命次数](mission-lives-manager.webp)

1. 在「原任务生命次数」页面填写所选服务器组的 WorldServer.ini。Manager 读取当前任务目录与原值。
2. 选择已安装该 Mod 的 Battle 服务。在任务组内填写所需难度的生命次数，取值 1–99。留空使用原值。
3. 启用并保存。重启所选 Battle 服务后，新开任务加载规则。其他 Battle 频道按各自配置运行。

Mod 在 Battle 服务装入原任务数据时应用配置。扣命、复活及失败仍由游戏原生流程处理。原任务 SQL 行和客户端资源归档保留。停用覆盖或清空某一难度并重启后，该难度沿用数据库原值。配置写入 Battle 服务的本地 `config.ini`，官方程序更新保留它。

Battle 日志中的 `mission mode <id>: native lives <old> -> <new>` 表示这一难度的数据已装入。导入任务继续在地图与任务导入中维护各自的生命次数。
