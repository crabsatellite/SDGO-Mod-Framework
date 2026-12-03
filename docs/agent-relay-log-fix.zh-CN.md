# Agent 中继日志修复

[English](agent-relay-log-fix.md) · [返回功能目录](../README.zh-CN.md)

修复 Agent 服务器自带中继日志把整数 IP 地址当作字符串输出、导致转发流量时读取无效内存的问题。

| mod | 运行在 | 负责 |
|---|---|---|
| `agent_relay_log_fix` | AgentServer | 整个功能 |

## 修复了什么问题

Agent 服务器内置的一条中继日志使用了字符串格式符输出整数 IP 地址，转发流量记录日志时会把整数当成指针解引用，导致读取无效内存甚至崩溃。

启用本修复后，在中继流量开始前将该条日志的格式符修正为整数格式，使中继日志正常输出而不再读取无效内存。

## 安装与生效

在 Agent 宿主运行 `install_server.ps1 -Role Agent` 安装服务端部分（见[安装说明](setup.zh-CN.md)）并重启 AgentServer。在 SDGO Mod Manager 的**「修复归档」**中显示为**「中继日志修复」**，状态为**「自动生效」**，没有需要调整的参数。

排查问题需要临时关闭时，点击**「显示开发信息」**关闭其开关并重启 AgentServer。服主与玩家联机配置见 [FRP 分发指南](frp-distribution.zh-CN.md)。

## 日志与排错

| 日志 | 含义 |
|---|---|
| `corrected native relay printf IP ...` | 日志格式已修正 |
| `native relay log already uses an integer IP specifier` | 原格式已为整数占位符，未做修改 |
| `native relay log format differs; no patch applied` | Agent 版本格式与预期不同，未做修改 |
| `required symbol agent.relay_log_format ...` | Agent 版本不受支持，本 Mod 不启用 |

## 技术细节

Mod 通过 AgentServer 已验证的符号 `agent.relay_log_format` 定位目标格式化字符串，在确认内容完全符合预期后，于中继启动前将字符串格式符替换为整数格式符；签名或内容不匹配时不做修改。
