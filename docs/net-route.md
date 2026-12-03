# Configured network endpoint routes

[简体中文](net-route.zh-CN.md) · [FRP connectivity](https://github.com/crabsatellite/SDGO-Mod-Framework/blob/master/docs/frp-distribution.md) · [Back to the feature index](https://github.com/crabsatellite/SDGO-Mod-Framework/blob/master/README.md)

**`客户端网络映射（FRP 联机）`** (`net_route`) is a client Mod that translates configured TCP/UDP destinations to the server owner's Sakura FRP (or other port-forwarding) public endpoints and restores the expected logical source address on incoming UDP packets. It is off by default and does not start, stop, or embed `frpc`.

## How players use it

1. Install the framework in **SDGO Mod Manager** (or bind the owner's profile under **`更新`** -> **`玩家联机同步：安装并跟随服主配置`**).
2. If the server owner gives you `SDGO-player-connection.zip`, close the game and extract it directly into your game root folder (next to `GOnline.exe`) so `sdgo/mods/net_route/config.ini` is placed inside `sdgo/` (do **not** use **`导入功能扩展包`** for this zip, as it contains only `config.ini`).
3. In Manager, select your client under **`游戏功能`** (Game features), turn on **`客户端网络映射（FRP 联机）`** (Client network routing), and launch the game with your normal launcher.

## Advanced editing in Manager (Developer mode)

Normally, owners generate `config.ini` through **`服主工具`** -> **`FRP 配置与分发`** (see [FRP connectivity](https://github.com/crabsatellite/SDGO-Mod-Framework/blob/master/docs/frp-distribution.md)). To inspect or edit individual fields in Manager, open **`开发者选项`** (Developer Options) at the bottom left, open **`客户端网络映射（FRP 联机）`** -> **`设置`** (Settings) to expose the 36 route fields (`LoginIPv4`, `LoginPort`, `RouteCount`, `Trace`, and `Route1`..`Route32`), click **`保存设置`** (Save settings), and restart the game.

Example `sdgo/mods/net_route/config.ini` with 2 routes:

```ini
[settings]
LoginIPv4=192.0.2.10
LoginPort=15001
RouteCount=2
Trace=0
Route1=tcp,192.0.2.10,15001,your-node.example.invalid,25001
Route2=udp,192.0.2.10,10001,your-node.example.invalid,26017
```

Each `RouteN` entry has 5 comma-separated fields: `protocol,logical_ipv4,logical_port,external_host,external_port`.

- **Protocols:** lowercase `tcp` or `udp`. TCP and UDP routes are matched separately.
- **Logical endpoint:** exact unicast IPv4 (`1..65535` port) used by the game (no wildcards).
- **External endpoint:** public IPv4 or DNS hostname (resolved once at client startup) and tunnel port (`1..65535`).
- **Uniqueness:** `RouteCount` is `1`–`32`. Logical keys must be unique per protocol; UDP routes cannot map to the same external IP/port, while multiple TCP logical aliases may share one gateway.

## Troubleshooting

- **Mod fails to load:** Invalid syntax, duplicate logical keys, colliding UDP external endpoints, or a login tuple missing its exact TCP route causes the Mod to reject loading cleanly before installing hooks.
- **Enable trace logging:** Set `Trace=1` (`输出网络诊断日志`) in developer settings and restart to log route definitions, the first 8 operations per route, and the first 32 unmatched destinations in `sdgo\logs\sdgo.log` (payloads and login fields are never logged).
- **Hook conflict with `net_probe`:** Keep **`网络诊断`** (`net_probe`) turned off when using **`客户端网络映射（FRP 联机）`**, since both hook `sendto`.
- **DNS or port updates:** Restart the client whenever `config.ini` or tunnel DNS records change.

## Technical details

- **Config precedence:** `config.ini` `[settings]` replaces `mod.ini` `[settings]` wholesale when present (no per-key mixing). Leaving `LoginIPv4` and `LoginPort` empty keeps legacy route-only behavior; when set, `net_route` supplies them at the verified `CommandLineToArgvW` call site while preserving trailing launcher arguments and events.
- **Winsock IAT coverage:** `net_route` hooks `GOnline.exe`'s `connect`, `sendto`, and `recvfrom` IAT imports (without modifying local bind ports, packet payloads, or nonblocking/error semantics; UDP source restoration covers zero-length datagrams, `MSG_PEEK`, and truncated `WSAEMSGSIZE` replies). Calls from separate DLLs or dynamically resolved via `GetProcAddress` are outside IAT hook coverage.
- **Server-side UDP pool:** See [Sakura setup guide](sakura-frp-setup.zh-CN.md) and [FRP build and verification](frp-testing.md).
