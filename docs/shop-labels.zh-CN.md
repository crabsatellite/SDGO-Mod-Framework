# 商城租赁与中文选项修复

[English](shop-labels.md) · [返回功能目录](../README.zh-CN.md)

解决 `GOnline-54BE1568-00C97000` 中商城销售选项名（例如泰文 `7วัน`）显示为问号的问题，在悬停详情、购买窗口和赠送窗口中明确显示「租赁 7 天」「永久」标签、实际数量与服主导出的中文选项名。

| mod | 运行在 | 负责 |
|---|---|---|
| `shop_labels` | 客户端 | 整个功能 |

## 功能说明

原版客户端按泰文代码页转换商城销售选项名，导致内容显示成问号。启用 `shop_labels` 后，悬停详情、购买下拉框与赠送下拉框可显示清晰的「租赁」「永久」标签与数值数量，并可读取服主商城目录导出的中文选项名。商品价格、币种、期限和实际购买流程保持原样。

本功能不是全局字体或聊天编码修复，也无法恢复数据库里已经存成问号的商品名。活动扭蛋币种显示由独立的[活动扭蛋币种显示修复](https://github.com/crabsatellite/SDGO-Mod-Framework/blob/master/docs/capsule-currency-fix.zh-CN.md)处理。

## 安装与设置

随客户端框架自动安装（或通过服主提供的客户端包或更新获取）。由于包含可调选项，本 Mod 在 SDGO Mod Manager 中位于**「游戏功能」**（而非**「内置修复」**）。

在 SDGO Mod Manager 进入**「游戏功能」** → **「商城物品显示」** → **「设置」**，调整后点击**「保存设置」**并重启客户端生效：

| Manager 选项 | 键 | 默认值 | 含义 |
|---|---|---|---|
| **显示永久物品标签** | `ShowPermanent` | `1` | 永久物品明确标为永久 |
| **显示租赁物品标签** | `ShowRental` | `1` | 显示实际租赁天数 |
| **使用自定义中文名称** | `UseUnicodeOverrides` | `1` | 从 `display.ini` 读取自定义中文选项名 |

开启服主管理权限时，详情页还提供**「打开服主管理」**快捷入口，可直接跳转到**「商城商品」**面板。

### 自定义中文选项名（`display.ini`）

`sdgo\mods\shop_labels\display.ini` 为 UTF-16LE 编码文件（也可由[商城商品管理](shop-catalog.zh-CN.md)导出）。某个选项命中租赁或永久标签时优先显示对应标签；否则读取 `display.ini` 中的自定义名称，且仅在 `Category`、`Validity`、`Payment`、`Price` 等数值业务字段仍与线上商品完全一致时才生效：

```ini
; 必须保存为 UTF-16LE 编码
[option:3806]
Category=1110549
Validity=7
Payment=2
Price=9900
Text=租赁 7 天
```

## 日志与排错

正常启用时，`sdgo\logs\sdgo.log` 会记录：

```text
shop_labels: rental/permanent labels enabled; <n> Unicode option overrides; prices and currency untouched
```

若 `display.ini` 格式异常会记录 `invalid shop display configuration`；编号或数值字段不匹配的过期条目会被自动忽略。

## 技术细节

客户端原用代码页 874（泰文）转换销售选项名。Mod 挂钩 `shop.buy_options.populate`、`shop.gift_options.populate` 与 `shop.tooltip.option` 记录当前正在绘制的选项行，再挂钩 `text.ansi_to_wide` 仅替换这些行的 CP874 转换（其余文字转换交回原函数）。租赁标志取自选项类别元数据（`GridData` type `0x22` 的 `+0x6D` 字节，通过 `shop_labels.grid_data` / `shop_labels.grid_find` 查询；原生只通过 `AL` 返回单字节，调用方必须使用字节返回类型以避免 `EAX` 高位残留干扰）。数量型商品从数值元数据恢复数量；悬停价格表显示紧凑文本，购买／赠送下拉框保留完整标签与原生格式化价格。

若使用独立的 `SDGO-ShopLabels-Patch` 包，请先关闭目标目录的游戏再运行：

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File .\Install.ps1 -Target "D:\Games\SDGO"
```

安装时会保留现有 core、`sdgo.ini`、其他 Mod 与符号（已有第三方 `d3d9.dll` 会被串联，目标版本不匹配则不安装）。可选参数：`-ConfigFile "D:\Share\runtime-display.ini"` 在安装时导入 `display.ini`；`-Uninstall` 卸载本 Mod（配置备份至 `sdgo\shop-backups\`）并保留共享框架。
