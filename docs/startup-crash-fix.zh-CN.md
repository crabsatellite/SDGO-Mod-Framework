# 开游戏随机崩溃修复

[English](startup-crash-fix.md) · [返回功能目录](../README.zh-CN.md)

修复读取界面引用缺失机体以及 Miles 音频初始化失败引发的启动闪退。

| mod | 运行在 | 负责 |
|---|---|---|
| `startup_crash_fix` | 客户端 | 整个功能 |

## 修复了什么问题

游戏启动后会随机挑选一组读取界面，但其中个别组引用的机体在当前客户端的机体数据里并不存在；一旦抽中，读取界面或点击登录时就会直接闪退。

启用本修复后，遇到机体缺失的读取组时，会自动改用之前（或之后）最近一组机体存在的读取界面，就像随机本来抽中了那一组一样，保证读取界面和登录动作始终有可用机体。即使可选的登录机体展示缩放能力不可用，原有读取组的缺失检查与防崩保护仍会保持启用。

在受支持的 Miles 音频库中，`SetCooperativeLevel` 失败后由共用清理流程释放一次 DirectSound 对象，音频库可以继续走原生备用驱动。DirectSound 初始化成功时继续使用原驱动。

## 安装与生效

本修复随客户端框架自动安装（或通过服主提供的客户端包或更新获取），重启客户端后生效。在 SDGO Mod Manager 的**「内置修复」**中显示为**「启动崩溃修复」**，状态为**「自动生效」**，没有需要玩家调整的参数。

排查问题需要临时关闭时，点击**「开发者选项」**关闭其开关并重启游戏即可。

## 日志与排错

第一次进入读取界面时，`sdgo\logs\sdgo.log` 会列出机体缺失的读取组：

```text
startup_crash_fix: loading set <组编号>: unit <机体编号> is not in this client's unit data
startup_crash_fix: <N> loading sets, <M> with a missing unit
startup_crash_fix: loading set <组编号> picked: its unit <机体编号> is missing, set <组编号> (unit <机体编号>) shown instead
```

| 日志 | 含义 |
|---|---|
| `N loading sets, M with a missing unit` | 共 N 组读取界面，其中 M 组抽中时原本会闪退 |
| `loading set ... picked: its unit ... is missing, set ... shown instead` | 本次启动原本会闪退，已改用替换组显示 |
| `... no set has a known unit; shown as the game would` | 当前客户端数据中没有可替换的读取组 |
| `required symbol gate.show_set_unit ...` | 客户端版本不受支持，本 Mod 不启用 |
| `login showcase fitting unavailable; original startup crash protection remains active` | 启动防崩保护已生效；更新框架可恢复扩展展示 |
| `Miles DirectSound initialization cleanup verified` | 本次游戏进程已启用音频清理修复 |

## 技术细节

游戏启动时（`CGameApp::SetState`、`SERVICE_LOGO`），读取界面（`0x0090C320`）通过 `srand(timeGetTime())` 随机抽取一组（`0x00904180`：类型 5 数据，从 27102 起按有机体的组数取随机），将编号写入 `+0x20E0`。随后从 27101 起遍历，对每组无载体组和抽中组调用显示函数（`0x008FE380`，符号 `gate.show_set_unit`）。对有机体的组，该函数到类型 2 数据表查询（`0x0059D2B0`，符号 `grid.find`），在 `+0x207C` 创建机体模型并直接读取记录 `+0x264` 处的名称而不检查是否找到（导致 `0x008FE610` 访问冲突）。

点击登录时，`0x008FEE30` 读取 `+0x20E0` 的编号并在 `+0x207C` 的模型上播放动作。Mod 挂钩 `gate.show_set_unit` 并将替换组编号写入 `+0x20E0`：替换组在原组之前时由 Mod 立即显示，在之后时交由遍历走到时显示，两种情况均只设置一台有效机体。参考客户端的 9 组读取界面中有 2 组缺失机体：第 27106 组（机体 25452）和第 27107 组（机体 25454）。
