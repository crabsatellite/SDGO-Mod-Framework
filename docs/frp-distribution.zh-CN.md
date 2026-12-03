# FRP 联机

[English](https://github.com/crabsatellite/SDGO-Mod-Framework/blob/master/docs/frp-distribution.md) · [返回功能目录](https://github.com/crabsatellite/SDGO-Mod-Framework/blob/master/README.zh-CN.md)

让玩家通过服主的 Sakura FRP 或其他 TCP/UDP 转发连接服务器。功能默认关闭，由服主配置后启用；玩家沿用原来的游戏启动器，电脑上不需要 Sakura 账号、Python 或专用联机脚本。

| Mod | 运行在 | 负责 |
|---|---|---|
| `net_route`（**「客户端网络映射（FRP 联机）」**） | 每个参与的客户端 | 把游戏连接的逻辑地址映射到公网入口，见[地址映射说明](https://github.com/crabsatellite/SDGO-Mod-Framework/blob/master/docs/net-route.zh-CN.md) |
| `agent_udp_pool`（**「Agent UDP 端口池」**） | 每个 Agent 服务器 | 为原生 Agent 复用有限的连续本地 UDP 端口池 |
| `agent_relay_log_fix`（**「中继日志修复」**） | 每个 Agent 服务器 | [中继日志修复](https://github.com/crabsatellite/SDGO-Mod-Framework/blob/master/docs/agent-relay-log-fix.zh-CN.md)，启用端口池时需要 |

## 方式一：使用 SDGO Mod Manager（推荐）

### 服主配置步骤

1. **启动转发隧道：** 在 Sakura FRP（或其他转发工具）先建立并运行 1 条登录 TCP 隧道和若干条 UDP 隧道。每个 UDP 端口池槽位对应一条 UDP 隧道，公网端口无需连续。
   假设服务端实际使用 `192.0.2.10`，登录 TCP 为 `15001`，UDP 池为 `10001..10004`，映射关系示例如下（实际使用时请全部替换为自己的地址和端口）：

   | 协议 | 主机本地目标 | 公网入口 |
   |---|---|---|
   | TCP | `192.0.2.10:15001` | `node.example.invalid:25001` |
   | UDP | `192.0.2.10:10001` | `node.example.invalid:26017` |
   | UDP | `192.0.2.10:10002` | `node.example.invalid:27103` |
   | UDP | `192.0.2.10:10003` | `node.example.invalid:28842` |
   | UDP | `192.0.2.10:10004` | `node.example.invalid:29531` |

2. **在 Manager 配置中继服 (Agent)：** 这一步单独在每个中继服（`AgentServer`）上启用并配置 **「Agent UDP 端口池」**。先停止 `AgentServer`，打开 **SDGO Mod Manager**，点击顶部**「添加目录」**加入 `AgentServer` 目录；进入**「游戏功能」**开启**「Agent UDP 端口池」**，点击**「设置」**填写**「端口池起始端口」** `10001` 和**「端口池容量」** `4` 并点击**「保存设置」**；确认**「内置修复」**中的**「中继日志修复」**处于自动生效状态，随后重启 `AgentServer`。
3. **设置 FRP 位置：** 打开左侧**「服主工具」** -> **「FRP 配置与分发」**，展开**「第一步：设置配置文件与游戏／服务器路径」**（已配置时显示为**「工作目录与配置文件路径（点此修改）」**），填写**「FRP 配置文件保存路径（.json，首次使用直接填写想新建的文件路径即可）」**和**「玩家联机包本地导出目录（可选，留空保存到默认导出文件夹）」**，点击**「保存位置设置」**。（首次配置还没有现成文件时，请在**「FRP 配置文件保存路径（.json，首次使用直接填写想新建的文件路径即可）」**输入框手动填写新的 `.json` 文件路径，例如 `D:\ExampleFeed\frp-profile.json`，保存时会自动创建。）
4. **填写端点与 UDP 端口池：**
   - 在**「服主端点配置」**填写**「服务端原登录 IP（一般填 127.0.0.1 或内网登录服 IP）」**（`192.0.2.10`）、**「服务端原登录端口（例如 5001）」**（`15001`）、**「Sakura TCP 公网域名或 IP」**（`node.example.invalid`）、**「Sakura TCP 公网端口（必填，1–65535，不能填 0）」**（`25001`）与**「Agent 通告 IP（一般填 127.0.0.1）」**（`192.0.2.10`，需与原生 Agent 通告给客户端的地址一致）。
   - 在**「UDP 端口池」**点击**「添加 UDP 端口」**，依次填入 `10001` -> `node.example.invalid:26017`、`10002` -> `27103`、`10003` -> `28842`、`10004` -> `29531`。
5. **保存并导出玩家包：** 点击底部保存栏的**「保存配置」**，再点击**「导出玩家配置包（先保存）」**生成并下载 `SDGO-player-connection.zip`。将该压缩包发给玩家（或将生成的 `config.ini` 纳入[服主配置与内容更新](https://github.com/crabsatellite/SDGO-Mod-Framework/blob/master/docs/owner-updates.zh-CN.md)）。

### 玩家启用步骤

1. 在 Manager 安装框架（或通过**「更新」** -> **「玩家联机同步：安装并跟随服主配置」**一键跟随服主配置）。
2. 如果单独收到服主发来的 `SDGO-player-connection.zip`：先关闭游戏，直接把 `SDGO-player-connection.zip` 解压到游戏根目录（`GOnline.exe` 所在目录，使 `sdgo/mods/net_route/config.ini` 落盘到 `sdgo/` 内）。注意：**不要**用**「导入功能扩展包」**导入 `SDGO-player-connection.zip`，因为它只包含 `config.ini`（不含 `mod.ini`）。
3. 打开 Manager -> **「游戏功能」**，开启**「客户端网络映射（FRP 联机）」**开关，之后用原来的启动器直接开游戏即可。

更完整的 Sakura 隧道对照步骤见 [Sakura FRP 设置教程](https://github.com/crabsatellite/SDGO-Mod-Framework/blob/master/docs/sakura-frp-setup.zh-CN.md)。

## 方式二：独立 `frp/` PowerShell 工具包

如果不使用 Manager，可在完整 `SDGO-ModFramework` 发行包的 `frp\` 文件夹（或独立 FRP Mod 包）中用 PowerShell 安装。先退出对应客户端和 Agent 程序。

1. 按实际端点填写 `owner-tools/owner-profile.example.json` 后生成两端配置：

   ```powershell
   python owner-tools/make_frp_profile.py --profile 我的服主配置.json --out D:\ExampleFeed\frp-export
   ```

   不运行生成器时，也可复制并填写 `payload/client/mods/net_route/config.example.ini` 与 `payload/agent/mods/agent_udp_pool/config.example.ini` 为 `config.ini`。
2. 安装到每个 Agent 目录（首次安装必须带 `-Profile`，防止未配置的 Agent 启用默认端口池）：

   ```powershell
   powershell -NoProfile -ExecutionPolicy Bypass -File .\install_frp.ps1 -Target D:\SDGO-Server\Agent1 -Role Agent -Profile D:\ExampleFeed\frp-export\agent\sdgo\mods\agent_udp_pool\config.ini
   ```

3. 安装到玩家客户端目录：

   ```powershell
   powershell -NoProfile -ExecutionPolicy Bypass -File .\install_frp.ps1 -Target D:\Games\SDGO -Role Client -Profile D:\ExampleFeed\frp-export\client\sdgo\mods\net_route\config.ini
   ```

4. 后续改服或更换隧道端口时，只需把生成的 `player-profile.zip` 发给玩家解压到游戏目录并重启游戏。

如需通过命令行单独卸载 FRP Mod（保留通用框架及其他 Mod）：

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File .\install_frp.ps1 -Target D:\Games\SDGO -Role Client -Uninstall
powershell -NoProfile -ExecutionPolicy Bypass -File .\install_frp.ps1 -Target D:\SDGO-Server\Agent1 -Role Agent -Uninstall
```

## 排错

- **只映射精确配置的地址：** 未知 P2P 目标不会被重定向，是否走 Agent 仍由游戏原生直连／转发策略决定。
- **修改后需重启：** 更改配置、节点域名或端口后，必须重启客户端或 AgentServer 才会重新读取。
- **关闭诊断冲突：** 联机映射时请保持**「网络诊断」**（`net_probe`）关闭，两者都会占用 `sendto` Hook。

## 技术细节

- **配置文件与优先级：** 客户端配置位于 `sdgo/mods/net_route/config.ini`，Agent 配置位于 `sdgo/mods/agent_udp_pool/config.ini`。`config.ini` 存在时整份覆盖 `mod.ini` 的 `[settings]`（不逐项混合），`config.example.ini` 仅为模板。
- **规则上限：** 最多 `32` 条总路由（`Route1`..`Route32`），其中 UDP 端口池最多 `31` 个连续端口（`1024..65535`）。
- **增量安装器校验与回滚：** `install_frp.ps1` 校验 `SHA256.json` 清单，拒绝框架降级，仅追加缺失的 FRP 符号节（`GOnline-54BE1568-00C97000`、`AgentServer-548A86BC-000D7000`），并把旧文件备份到 `sdgo/install-receipts/`。
- **登录参数与开发测试：** `net_route` 在已验证的 `CommandLineToArgvW` 调用点注入 `LoginIPv4` / `LoginPort`，不改写启动器文件或其余参数。构建与自动化测试见 [FRP build and verification](https://github.com/crabsatellite/SDGO-Mod-Framework/blob/master/docs/frp-testing.md)。
