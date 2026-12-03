# Agent 房间视图错误转发修复

[English](agent-room-view-error-fix.md) · [返回功能目录](../README.zh-CN.md)

修复房间操作时偶尔弹出与实际情况无关的错误提示。

| mod | 运行在 | 负责 |
|---|---|---|
| `agent_room_view_error_fix` | AgentServer | 整个功能 |

## 修复了什么问题

玩家在房间执行操作时，原版 AgentServer 转发 BattleServer 返回的房间错误回复时只传了前一半数据，导致客户端读取到无关内存并弹出莫名其妙的错误提示框。

启用本修复后，完整的错误回复会被原样送达客户端；房间操作确实失败时，客户端仍会收到并显示对应的原生错误。

## 安装与生效

将服务端框架包安装到所有承载玩家的 AgentServer 并重启这些 AgentServer 进程；客户端无需配套组件。在 SDGO Mod Manager 的**「修复归档」**中显示为**「房间视图错误转发修复」**，状态为**「自动生效」**，没有需要配置的参数。

排查问题需要临时关闭时，点击**「显示开发信息」**关闭其开关并重启 AgentServer。

## 日志与排错

检查每台 AgentServer 的 `sdgo\logs\sdgo.log` 确认 `agent_room_view_error_fix` 已加载；所有转发玩家请求的 AgentServer 都需要安装该修复。

## 技术细节

原版 AgentServer 会将原生房间视图错误回复 `0x0880` 正确路由给已登录玩家，但仅转发 BattleServer 八字节回复中的前四个字节，造成错误字段缺失。本 Mod 只在已验证的 Agent 转发调用处保留完整的八字节回复，目标玩家、原生错误码、发送标志、房间逻辑及其他数据包均保持原版行为。
