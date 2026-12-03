# FRP connectivity

[简体中文](frp-distribution.zh-CN.md) · [Back to the feature index](../README.md)

Allow players to connect to your server through Sakura FRP or other TCP/UDP port forwarding. This feature is off until configured by the server owner. Players use their existing game launcher and do not need a Sakura account, Python, or a special launch script.

| Mod | Runs on | Role |
|---|---|---|
| `net_route` (**`客户端网络映射（FRP 联机）`**) | Every participating client | Maps configured logical game endpoints to public FRP addresses; see [endpoint routes](net-route.md) |
| `agent_udp_pool` (**`Agent UDP 端口池`**) | Every AgentServer | Binds a bounded contiguous pool of local UDP ports |
| `agent_relay_log_fix` (**`中继日志修复`**) | Every AgentServer | [Relay log fix](agent-relay-log-fix.md), required when the UDP pool is active |

## Method A: SDGO Mod Manager (Recommended)

### Server owner setup

1. **Start your tunnels:** Create and run your TCP login tunnel and UDP pool tunnels in Sakura FRP (or your forwarding tool) first. Each local UDP pool port needs its own UDP tunnel; public ports do not need to be consecutive.
   For example, if your server uses `192.0.2.10` with login TCP port `15001` and Agent UDP pool `10001..10004`, map them to your actual public endpoints (replace the example host and ports below with your own):

   | Protocol | Server local target | Public tunnel endpoint |
   |---|---|---|
   | TCP | `192.0.2.10:15001` | `node.example.invalid:25001` |
   | UDP | `192.0.2.10:10001` | `node.example.invalid:26017` |
   | UDP | `192.0.2.10:10002` | `node.example.invalid:27103` |
   | UDP | `192.0.2.10:10003` | `node.example.invalid:28842` |
   | UDP | `192.0.2.10:10004` | `node.example.invalid:29531` |

2. **Configure `中继服 (Agent)` (`AgentServer`) in Manager:** Separately configure **`Agent UDP 端口池`** (Agent UDP port pool) on each `AgentServer`. Stop `AgentServer`, open **SDGO Mod Manager**, click **`添加目录`** (Add folder) to add your `AgentServer` folder, open **`游戏功能`** (Game features), turn on **`Agent UDP 端口池`**, click **`设置`** (Settings), set **`端口池起始端口`** (First port) to `10001` and **`端口池容量`** (Pool size) to `4`, and click **`保存设置`** (Save settings). Verify **`中继日志修复`** (Relay log fix) is active under **`内置修复`** (Built-in Fixes), then restart `AgentServer`.
3. **Set FRP file locations:** Open **`服主工具`** (Owner tools) -> **`FRP 配置与分发`** (FRP configuration and distribution). Expand **`第一步：设置配置文件与游戏／服务器路径`** (Step 1: Set config file & game/server paths) / **`工作目录与配置文件路径（点此修改）`** (Working dir & config file paths — click to edit), enter paths for **`FRP 配置文件保存路径（.json，首次使用直接填写想新建的文件路径即可）`** (FRP profile JSON save path — type a new `.json` file path directly on first use, e.g. `D:\ExampleFeed\frp-profile.json`) and **`玩家联机包本地导出目录（可选，留空保存到默认导出文件夹）`** (Optional local export folder for player connection packs), and click **`保存位置设置`** (Save location settings).
4. **Enter endpoints & UDP pool:**
   - Under **`服主端点配置`** (Owner endpoint config), fill **`服务端原登录 IP（一般填 127.0.0.1 或内网登录服 IP）`** (`192.0.2.10`), **`服务端原登录端口（例如 5001）`** (`15001`), **`Sakura TCP 公网域名或 IP`** (`node.example.invalid`), **`Sakura TCP 公网端口（必填，1–65535，不能填 0）`** (`25001`), and **`Agent 通告 IP（一般填 127.0.0.1）`** (`192.0.2.10`, matching the IP your native Agent advertises to clients).
   - Under **`UDP 端口池`** (UDP port pool), click **`添加 UDP 端口`** (Add UDP port) to add each row (`10001` -> `node.example.invalid:26017`, `10002` -> `27103`, `10003` -> `28842`, `10004` -> `29531`).
5. **Save and export:** Click **`保存配置`** (Save configuration) and then **`导出玩家配置包（先保存）`** (Export player connection package, saving first) in the bottom bar to download `SDGO-player-connection.zip`. Distribute `SDGO-player-connection.zip` to players (or include the updated `config.ini` in your [owner profile](owner-updates.md)).

### Player setup

1. Install the framework in Manager (or bind the owner's profile under **`更新`** -> **`玩家联机同步：安装并跟随服主配置`**).
2. Close the game, extract `SDGO-player-connection.zip` directly into the game root folder (next to `GOnline.exe`, so `sdgo/mods/net_route/config.ini` is written inside `sdgo/`). Do **not** use **`导入功能扩展包`** (Import Feature Pack) for `SDGO-player-connection.zip`, because this small zip contains only `config.ini` without `mod.ini`.
3. Open Manager -> **`游戏功能`** (Game features), turn on **`客户端网络映射（FRP 联机）`** (Client network routing), and start the game normally with your existing launcher.

## Method B: Standalone `frp/` PowerShell Kit

If you are not using Manager, open the `frp\` folder inside the `SDGO-ModFramework` release package (or standalone FRP kit) in PowerShell. Stop the target client and AgentServer processes first.

1. Copy and edit `owner-tools/owner-profile.example.json` with your logical service address, UDP pool, and public endpoints, then generate the client and Agent configs:

   ```powershell
   python owner-tools/make_frp_profile.py --profile my-owner-profile.json --out D:\ExampleFeed\frp-export
   ```

   Without Python, copy `payload/client/mods/net_route/config.example.ini` and `payload/agent/mods/agent_udp_pool/config.example.ini` to `config.ini` and edit them directly.
2. Install onto each AgentServer (passing `-Profile` is required on first install):

   ```powershell
   powershell -NoProfile -ExecutionPolicy Bypass -File .\install_frp.ps1 -Target D:\SDGO-Server\Agent1 -Role Agent -Profile D:\ExampleFeed\frp-export\agent\sdgo\mods\agent_udp_pool\config.ini
   ```

3. Install onto a player client:

   ```powershell
   powershell -NoProfile -ExecutionPolicy Bypass -File .\install_frp.ps1 -Target D:\Games\SDGO -Role Client -Profile D:\ExampleFeed\frp-export\client\sdgo\mods\net_route\config.ini
   ```

4. For later endpoint updates, send players `player-profile.zip` (generated alongside the export) to extract into their game folder and restart the game.

To uninstall only the FRP mods via CLI without removing the rest of the framework:

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File .\install_frp.ps1 -Target D:\Games\SDGO -Role Client -Uninstall
powershell -NoProfile -ExecutionPolicy Bypass -File .\install_frp.ps1 -Target D:\SDGO-Server\Agent1 -Role Agent -Uninstall
```

## Troubleshooting

- **Only configured endpoints are mapped:** Unknown P2P destinations are not redirected; native direct/relay selection still decides when Agent is used.
- **Restart after edits:** Endpoint and DNS changes require restarting the game client or AgentServer to take effect.
- **Diagnostic conflict:** Leave **`网络诊断`** (`net_probe`) turned off during routing sessions, as both Mods hook `sendto`.
- **Sakura step-by-step guide:** See [Sakura FRP setup guide](sakura-frp-setup.zh-CN.md).

## Technical details

- **Configuration files & precedence:** Client routes live in `sdgo/mods/net_route/config.ini`; Agent pool settings live in `sdgo/mods/agent_udp_pool/config.ini`. When `config.ini` exists, its `[settings]` section is authoritative without per-key mixing; otherwise `[settings]` in `mod.ini` is read. `config.example.ini` is a template only.
- **Limits:** Up to `32` total routes (`Route1`..`Route32`), with at most `31` UDP pool ports (`1024..65535`).
- **Incremental kit integrity & rollback:** `install_frp.ps1` verifies `SHA256.json` checksums across binaries and metadata, rejects framework downgrades, appends only missing FRP symbol sections (`GOnline-54BE1568-00C97000`, `AgentServer-548A86BC-000D7000`), and backs up replaced files to `sdgo/install-receipts/`.
- **Login & Winsock coverage:** `net_route` supplies `LoginIPv4` / `LoginPort` at the verified `CommandLineToArgvW` call site without altering launcher files or trailing arguments.
- **Developer build & test commands:** See [FRP build and verification](frp-testing.md).
