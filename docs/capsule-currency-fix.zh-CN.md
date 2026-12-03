# 活动扭蛋币种显示修复

[English](capsule-currency-fix.md) · [返回功能目录](../README.zh-CN.md)

将活动扭蛋机 9301 在列表与购买确认框中的 **99 G币** 纠正为 **99 代币**。

| mod | 运行在 | 负责 |
|---|---|---|
| `capsule_currency_fix` | 客户端 | 整个功能 |

## 修复了什么问题

服务端对活动扭蛋机 9301 本来就按代币扣费（`tbl_ItemMachinePrice` 为 `Type=2, Price=99`），但未修复的客户端记录将其标为 G币，导致机台列表与购买确认框都显示成 **99 G币**。

启用本修复后，93 号机（ID 9301）在列表和购买确认框中均显示为 **99 代币**，其余机台、价格、奖池与服务端扣费规则保持不变。它与商城中文选项修复、可选的扭蛋机编辑器相互独立，可以同时使用。

## 安装与生效

本修复随客户端框架自动安装（或通过服主提供的客户端包或更新获取），重启客户端后生效。仅需要此项修复的客户端，也可在游戏关闭时通过 SDGO Mod Manager 的**「导入功能扩展包」**导入 `SDGO-CapsuleCurrencyFix-<版本>.zip` 后启动游戏。

在 SDGO Mod Manager 的**「内置修复」**中显示为**「活动扭蛋币种显示修复」**，状态为**「自动生效」**，没有需要配置的参数。排查问题需要临时关闭时，点击**「开发者选项」**关闭其开关并重启客户端。

## 日志与排错

可在游戏内按以下步骤核对：

1. 进入「活动扭蛋机」，确认 93 号机（ID 9301）显示为 **99 代币**，其他机台币种不变。
2. 打开购买确认框后取消，确认币种、价格以及当前／预计余额均使用代币。
3. 查看 `sdgo\logs\sdgo.log`，应同时包含 `capsule_currency_fix: loaded ...` 与一条结果行：

| 日志 | 含义 |
|---|---|
| `activity machine 9301 display currency corrected from type 0 ...` | 列表副本和客户端注册记录已纠正 |
| `... is already type 2 (token); no change made` | 原记录已为代币，未做修改 |
| `activity machine 9301 display fix refused (<原因>)` | 某项校验未通过，未写入任何数据，需进一步排查 |
| `required symbol capsule.activity.load_items ...` | 客户端版本不受支持，本 Mod 不启用 |

## 技术细节

活动机列表加载完成后，Mod 定位机台 9301，核对价格仍为 99 且记录布局符合预期后，将列表与购买确认框共同读取的客户端内存记录中的币种改为代币；任何校验失败都不写入数据。游戏文件、服务器数据、价格、奖池与扣款逻辑均不被修改。开发细节见 [mods/capsule_currency_fix/README.md](../mods/capsule_currency_fix/README.md)。
