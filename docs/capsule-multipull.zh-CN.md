# 扭蛋一键十连抽（`capsule_multipull_client` & `capsule_multipull_server`）

面向真联机环境的服务端权威原子十连抽系统，支持**活动扭蛋**、**收藏扭蛋**、**普通 GP 扭蛋**与**普通代币扭蛋**。

> 交互体验参考 B 站作者 **[孤独的厨二](https://space.bilibili.com/17327084)** 的设计，并按 `SDGO-Mod-Framework` 联机鉴权通道与单事务原生约束独立重写。

## 核心机制

- **已鉴权扩展传输（`0x1040..0x1041`）**：
  - `capsule_multipull_server.dll`（`WorldServer`）经 `SdgoFriendUnitGiftRegisterExtensionV1` 注册 `0x1040`（能力探测）与 `0x1041`（十连执行）指令。
  - `capsule_multipull_client.dll`（`GOnline`）经 `friend_unit_gift_client`（`>= 0.1.14`）发起请求，并在普通/代币扭蛋发奖后通过 `SdgoFriendUnitGiftClientQueueUnitSyncV1` 自动同步新增机库机体。
- **单事务原子结算与幂等防重**：
  - 服务端按数据库 `tbl_ItemMachinePrice` / `tbl_MachinePrice` / `tbl_CoinMachinePrice` 核对实时单价与币种，并在账号级 `sp_getapplock` 与 `sdgo_capsule_multipull.Requests`（16 字节请求 GUID）保护下防止网络重试重复扣费。
  - 一次性扣除 `10 × 单价`（`sp_PocketGP_IO` / `sp_GameCoin_IO`）并在同一 `ITransactionLocal` 事务内执行 10 次发奖；收藏扭蛋（`sdgo_collection_capsule.Draw`）同一事务内可即时看到前序抽取结果，十连内不重复；若中途遭遇限额、机库格满、保管库满或奖池耗尽，整批立即回滚，零部分扣款与残余道具。
- **客户端两步确认与 10 项清单面板**：
  - 在原生购买确认框 `f_buy_dlg` 内自动挂载 `十连抽取` 按钮：首次点击将费用栏实时预览为 `10 × 单价` 与剩余余额并切换为 `确认十连`，二次点击才实际发包。
  - 抽取完成后即时刷新本机 GP/代币余额，并在扭蛋大厅页面内打开原生控件构成的 10 行结果清单（按等级着色、显示保管库/机库去向与 GP 礼券加成），支持一键「再来十连」。

## 配置说明

- 服务端（`mods/capsule_multipull_server/mod.ini`）：`Enabled`、`MaxPullCount`（默认 `10`）、`AllowActivity`、`AllowOrdinary`、`AllowCoin`、`MaxDropBoxPending`（默认 `5000`）。
- 客户端（`mods/capsule_multipull_client/mod.ini`）：`Enabled`（`0`/`1`）。
