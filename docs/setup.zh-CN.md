# 安装与配置

[English](setup.md) · [返回功能目录](../README.zh-CN.md)

先安装基础修复，再选择需要的玩法扩展或联机工具。按各功能标明的安装位置安装；
跨客户端/服务端的功能需要配套部分，新账号规则等仅服务端功能不需要玩家安装客户端 Mod。

## 支持的游戏版本

本框架基于 B 站 UP 主屮仔丿发布的 SD敢达 Ultimate Repack 整合包（[视频 BV1Qa4y1z7eW](https://www.bilibili.com/video/BV1Qa4y1z7eW/)）开发和测试，
客户端与服务端都来自这套整合包。本项目不提供整合包或其中的游戏文件。

| 程序 | 对应程序 | 已知发行版 |
|---|---|---|
| `GOnline.exe` | 游戏客户端 | SD敢达 Ultimate Repack v1.2（及其底包客户端） |
| `BattleServer.exe` | 对战服务器（`BattleServer1..N` 目录） | 同一整合包的服务端 |
| `AgentServer.exe` | Agent 中继服务器 | Agent 中继服务器（负责转发联机数据） |
| `WorldServer.exe` | World 服务器 | 世界服务器（负责登录、角色、机库、商城与结算） |

框架只修改它能校验的代码。遇到其它版本时，框架仍会安全加载，在日志中提示找不到匹配的符号文件并关闭所有 Mod，游戏本身不受影响；见[其它游戏版本](#其它游戏版本)和[技术细节](#技术细节)。

## 安装

### 方式一：使用 SDGO Mod Manager（推荐）

1. 从[最新发布](https://github.com/crabsatellite/SDGO-Mod-Framework/releases/latest)下载 `SDGO-ModFramework-<版本>.zip` 并解压（若游戏目录已包含管理器，也可直接打开顶部的 **0_更新与管理**）。
2. 先关闭准备管理的游戏客户端或服务端，运行 **SDGO Mod Manager.exe**，点击顶部**「添加目录」**，分别选择客户端目录（含 `GOnline.exe`）及需要管理的服务端目录（`BattleServer`、`AgentServer`、`WorldServer`）。
3. Manager 会自动安装框架，并在左侧**「游戏功能」**列出可管理的 Mod。点击卡片开关即可开启或关闭单个功能，也可以在页面底部展开**「分类总开关（排查问题用）」**一次启停整类功能。
4. 需要调参数的功能可点击卡片上的**「设置」**，修改后点**「保存设置」**，然后重启对应的游戏客户端或服务端即可生效。

如果玩家要跟随服主发布的整合配置和自定义内容，可在左侧**「更新」**页使用**「玩家联机同步：安装并跟随服主配置」**一键绑定；详见[服主配置与内容更新](owner-updates.zh-CN.md)。

修改新账号默认规则（默认 5,000 GB、0 MB、下士 1 阶、首次建档最多自动赠送 1 台机体）时，在 WorldServer 目录下打开**「游戏功能」** -> **「新账号默认配置」** -> **「设置」**，修改后点**「保存设置」**并重启 WorldServer。已有角色与机库不重置，测试时请使用全新账号；详见[新账号起始资料修复](new-account-profile.zh-CN.md)。

### 方式二：PowerShell 脚本安装（命令行）

需要 Windows 自带的 Windows PowerShell 5.1，不需要 VC++ 运行库。解压 `SDGO-ModFramework-<版本>.zip` 后，在解压目录打开 PowerShell。

#### 客户端（需要客户端组件的功能）

先关闭游戏，然后：

```powershell
powershell -ExecutionPolicy Bypass -File .\install_client.ps1 -GameDir "D:\Games\SDGO"
```

`-GameDir` 是 `GOnline.exe` 所在目录。

* 用什么方式启动游戏都可以（任何启动器、快捷方式、直接运行 `GOnline.exe`）：Windows 总是从 `GOnline.exe` 所在目录加载 `d3d9.dll`。
* 不影响其它 mod。通过其它 DLL 加载的插件（例如 Ultimate Repack 的 `dinput8.dll` + `SDPlus.dll`）照常工作；如果目录里已有别的 `d3d9.dll`，安装脚本会将其改名为 `d3d9_chain.dll` 并串联。
* 重复运行即为更新：保留开关状态和已改动的设置；加 `-OverwriteConfig` 则恢复随包默认值。
* 手动安装：把 `client\` 里的内容复制到游戏目录（`GOnline.exe` 旁边），会覆盖随包默认配置。
* 检查：进游戏后 `sdgo\logs\sdgo.log` 开头应有 `core: SDGO core started by d3d9 loader ...`、`symbols: N of N verified`，以及每个启用的 Mod 一行 `loaded <mod>`。

#### 对战服务器（架服务器的人）

只有标明需要对战服务器的功能才需要安装。先停止对战服务器，然后：

```powershell
powershell -ExecutionPolicy Bypass -File .\install_server.ps1 -ServerRoot "D:\SDGO-Server\Server"
```

`-ServerRoot` 可以是单个对战服务器目录（含 `BattleServer.exe`），也可以是包含多个子目录的上级目录（`BattleServer1`、`BattleServer2`……）；`-Only BattleServer3` 只装指定目录。装完再启动对战服务器。已有的 `winmm.dll` 会自动串联，更新时保留设置。

#### Agent 服务器

联机工具、服务端网络保护、中继日志修复、房间视图错误修复、长房名代理（`room_titles_agent`）和[好友机体赠送](friend-unit-gift.zh-CN.md)的 Agent 部分使用同一个服务器安装器，指定 `-Role Agent`：

```powershell
powershell -ExecutionPolicy Bypass -File .\install_server.ps1 -ServerRoot "D:\SDGO-Server\Server\AgentServer1" -Role Agent
```

服主和玩家的 FRP 配置分发见 [FRP 分发指南](frp-distribution.zh-CN.md)。

#### World 服务器

先停止目标 WorldServer，再使用 `-Role World` 安装：

```powershell
powershell -ExecutionPolicy Bypass -File .\install_server.ps1 -ServerRoot "D:\SDGO-Server\Server\WorldServer" -Role World
```

Base 和 Full 包均包含默认启用的 World 基础修复（[新账号规则](new-account-profile.zh-CN.md)、[军衔修复](rank-progression-fix.zh-CN.md)、[服务端网络保护](server-net-safety.zh-CN.md)和[好友列表修复](friend-list-fix.zh-CN.md)的服务端部分）。Full 包另含自动机库容量、收藏扭蛋、商城商品管理、自定义贴纸目录、终极强化服务端（`oc_custom_server`）和好友机体赠送（默认关闭，由服主在 Manager 开启）等 World 玩法功能。装完重启 WorldServer，并在 `sdgo\logs\sdgo.log` 确认 `loaded` 与 `new-account defaults active` 记录。

只停用某个功能时，在 Manager 中关闭它并重启 World；卸载整个 World 框架时才使用 `-Role World -Uninstall`。

## 卸载

只想停用某个功能时，在 Manager 关闭对应开关（或用**「分类总开关（排查问题用）」**一次关闭整类功能）并重启游戏或服务器即可。

如需彻底移除目录内的整套框架：

```powershell
powershell -ExecutionPolicy Bypass -File .\install_client.ps1 -GameDir "D:\Games\SDGO" -Uninstall
powershell -ExecutionPolicy Bypass -File .\install_server.ps1 -ServerRoot "D:\SDGO-Server\Server" -Uninstall
```

脚本会把加载器 DLL 和 `sdgo\` 移入回收站，并把串联的 `d3d9.dll`/`winmm.dll` 恢复原名。

## 排错

所有诊断都写在 exe 旁边的 `sdgo\logs\sdgo.log`（上一次运行是 `sdgo.prev.log`）。

| 日志 | 含义 |
|---|---|
| 完全没有 `sdgo.log` | 加载器没运行：DLL 不在 exe 旁边，或被其它程序替换了 |
| `no symbol file for host ...` | 不支持的 exe 版本；所有 mod 关闭，游戏不受影响 |
| `symbol X rejected: byte +N is .., expected ..` | 该地址的代码不同（其它补丁或不同版本）；需要 `X` 的 mod 关闭 |
| `required symbol X ...` / `0 of N mods active` | 某个 mod 需要的 symbol 校验失败，未启动 |

各功能自己的日志见其说明。

## 技术细节

### 宿主标识与符号文件

每个 exe 版本有一个由 PE 头生成的 *host key*（`<exe 名>-<TimeDateStamp>-<SizeOfImage>`），并在 `sdgo\symbols\` 中对应同名 `.ini` 文件：

| exe | host key |
|---|---|
| `GOnline.exe` | `GOnline-54BE1568-00C97000` |
| `BattleServer.exe` | `BattleServer-548A891D-0046C000` |
| `AgentServer.exe` | `AgentServer-548A86BC-000D7000` |
| `WorldServer.exe` | `WorldServer-548A86E3-0010C000` |

命令行安装脚本运行输出会打印检测到的 host key。

### 其它游戏版本

其它版本的 `GOnline.exe`、`BattleServer.exe`、`AgentServer.exe` 或 `WorldServer.exe` 需要新增对应的 `sdgo\symbols\<host key>.ini`（见[符号文件说明](framework.md#symbol-files)），在此之前框架会加载但保持所有 Mod 关闭。

### 配置文件与包结构

每个客户端或服务器目录均有一份 `sdgo\sdgo.ini`：

| 节 / 键 | 含义 |
|---|---|
| `[core] log_level` | `0` 调试、`1` 信息（默认）、`2` 警告、`3` 错误 |
| `[loader] chain_d3d9` / `chain_winmm` | 代替系统副本转发到的另一个 DLL，相对 exe 目录（安装脚本自动设置） |
| `[categories] <分类>=0` | 关闭整个分类（`fixes`、`gameplay`、`network`、`development`） |
| `[features] <功能>=0` | 关闭一项完整功能（例如 `pvp-ai=0`） |
| `[mods] <id>=0` | 关闭单个 Mod（例如 `net_probe=0`） |
| `[crash]` | 本地离线崩溃诊断（`enabled=1`、`dialog=1`、`include_minidump=1`、`max_archives=20`；见[本地崩溃诊断包](crash-reporting.zh-CN.md)） |

分类/功能开关不能强行开启自身已禁用的 Mod，诊断工具默认关闭，跨宿主功能需在相应客户端和服务器分别设置。

使用独立 `config.ini` 的 Mod 会优先读取其中的 `[settings]`，没有该文件时回退读取 `mod.ini` 的 `[settings]`（例如新账号规则保存在 `sdgo/mods/new_account_profile/config.ini`）。所有功能共用框架（客户端 `d3d9.dll`、服务端 `winmm.dll`、`sdgo/core.dll`、符号文件和 `sdgo/sdgo.ini`），Mod 位于 `sdgo/mods/<id>/`；`CONTENTS.md` 和 `sdgo/catalog.json` 列出当前包选入的功能。命令行脚本更新时保留开关、设置、声明的用户配置文件及其他已安装 Mod。

### 从源码构建

需要 Visual Studio 2022（C++ 工具）、CMake 3.20+ 与 Python 3.10+（仅构建工具使用），两端都是 32 位（`Win32`）：

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A Win32
cmake --build build --config Release
powershell -ExecutionPolicy Bypass -File tools\package.ps1     # 生成 dist\SDGO-ModFramework-<版本>.zip
```

安装脚本也能直接从构建目录安装：`tools\install_client.ps1 -GameDir ... -Source build\stage\Release\client`。
