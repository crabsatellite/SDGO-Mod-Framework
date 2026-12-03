# 客户端地址与端口映射

[English](net-route.md) · [FRP 联机分发指南](frp-distribution.zh-CN.md) · [返回功能目录](../README.zh-CN.md)

**「客户端网络映射（FRP 联机）」**（`net_route`）是客户端 Mod，负责把游戏尝试连接的逻辑地址转换为服主 Sakura FRP（或其他端口转发）的公网地址和端口，并在 UDP 收包时恢复游戏期望的逻辑来源地址。它默认关闭，不负责启动、停止或内置 `frpc`。

## 玩家使用方式

1. 在 **SDGO Mod Manager** 中安装框架（或通过**「更新」** -> **「玩家联机同步：安装并跟随服主配置」**一键跟随服主配置）。
2. 若服主单独发来 `SDGO-player-connection.zip`：先关闭游戏，将该压缩包直接解压到游戏根目录（`GOnline.exe` 所在目录），使 `sdgo/mods/net_route/config.ini` 放到 `sdgo/` 目录内（不要用**「导入功能扩展包」**，因为该压缩包只含 `config.ini`、不含 `mod.ini`）。
3. 在 Manager 的**「游戏功能」**找到**「客户端网络映射（FRP 联机）」**并打开开关，之后照常使用原启动器开游戏即可。

## 在 Manager 中查看或手动修改（开发模式）

通常由服主通过**「服主工具」** -> **「FRP 配置与分发」**自动生成配置（见 [FRP 联机分发指南](frp-distribution.zh-CN.md)）。如需在 Manager 中查看或微调具体条目，可打开左下角**「开发者选项」**，打开**「客户端网络映射（FRP 联机）」** -> **「设置」**展开全部 36 项配置字段（`LoginIPv4`、`LoginPort`、`RouteCount`、`Trace` 以及 `Route1`..`Route32`），修改后点击**「保存设置」**并重启客户端生效。

双路由 `sdgo/mods/net_route/config.ini` 示例：

```ini
[settings]
LoginIPv4=192.0.2.10
LoginPort=15001
RouteCount=2
Trace=0
Route1=tcp,192.0.2.10,15001,your-node.example.invalid,25001
Route2=udp,192.0.2.10,10001,your-node.example.invalid,26017
```

每条 `RouteN` 按逗号分隔 5 个字段：`协议,游戏逻辑IPv4,逻辑端口,公网域名或IPv4,公网端口`。

- **协议：** 小写 `tcp` 或 `udp`，TCP 与 UDP 规则分开匹配。
- **逻辑端点：** 游戏实际连接的精确单播 IPv4 与端口（`1`–`65535`），不支持通配符。
- **公网端点：** 公网 IPv4 或域名（客户端启动时解析一次）以及隧道公网端口（`1`–`65535`）。
- **唯一性与数量：** `RouteCount` 范围为 `1`–`32`；同协议下逻辑端点不能重复，UDP 不允许两条规则解析到同一公网端点，多条 TCP 逻辑别名可共享同一公网网关。

## 排错

- **配置非法导致未加载：** 语法错误、同协议重复逻辑端点、UDP 公网端点冲突或填写了登录项但缺少精确 TCP 路由时，整个 Mod 会拒绝加载并保持原网络行为。
- **开启诊断日志：** 在开发模式设置中开启**「输出网络诊断日志」**（`Trace=1`）并重启游戏，会在 `sdgo\logs\sdgo.log` 记录路由规则、每条规则前 8 次收发以及最初 32 次未匹配目标（不记录包内容或登录字段）。
- **与 `net_probe` 冲突：** 请保持**「网络诊断」**（`net_probe`）处于关闭状态，因为两者都会占用 `sendto` Hook。
- **变更后未生效：** 修改配置、节点域名或端口后请重启客户端。

## 技术细节

- **配置覆盖与登录注入：** `config.ini` 存在时整份覆盖 `mod.ini` 的 `[settings]`（不逐项混合）。登录项留空时仅做地址映射；填写后只在已验证的原生 `CommandLineToArgvW` 调用点注入 `LoginIPv4` / `LoginPort`，保留其余启动参数与启动器事件。
- **Winsock IAT 覆盖范围：** 覆盖主程序 EXE 的 `connect`、`sendto` 与 `recvfrom` 三个 Winsock 导入，不改动本地 bind 端口、包内容、错误码或非阻塞语义；UDP 来源还原覆盖空包、`MSG_PEEK` 及截断包（`WSAEMSGSIZE`）。其他 DLL 内部调用或通过 `GetProcAddress` 动态获取的 API 不在本 IAT Hook 范围内。
- **服务端配合：** 主机原生 UDP 端口池见 [Sakura 设置说明](sakura-frp-setup.zh-CN.md)和[构建与自动化验证](frp-testing.md)。
