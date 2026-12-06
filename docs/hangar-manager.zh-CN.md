# 机库整理与重复机体兑换

[English](hangar-manager.md) · [返回功能目录](../README.zh-CN.md)

![重复机体兑换预览与取消](hangar-manager-demo.webp)

`hangar_manager` 在游戏原生「机体管理」页的「机体锁定/解除」「机体解体」旁直接增加 **「一键整理」** 和 **「重复兑换」** 按钮。整个流程都在原游戏页面内完成，没有额外悬浮窗或热键，平时游玩也不需要一直开着 **SDGO Mod Manager**。

| 项目 | 说明 |
|---|---|
| 配置方 | **服主**安装一次服务端通道；**玩家**启用客户端 Mod 并设置保留偏好 |
| 生效位置 | 客户端（`hangar_manager`）+ 服务端通道（「机库整理与批量回收服务端」） |
| 作用 | 在服务端事务中一键整理机库槽位，并预览、批量兑换重复机体换取 GB 或经验胶囊 |

## 服主配置：安装服务端通道

整理与 GB 批量兑换由服务端执行，服主需要先安装一次服务端通道（无需重启 WorldServer）：

1. 打开 **SDGO Mod Manager**，若左侧未展开「服主工具」，点击左下角「我是服主：显示服主工具」。
2. 进入左侧「服主工具」→「机库整理与批量回收服务端」。
3. 选择同时包含 **`DB Game`**、**`DB Member`** 和 **`DB StoreBilling`** 的原生服务器 INI（三个库需在同一 SQL 实例），点击「保存位置设置」。
4. 点击「检查服务端」确认数据库结构，再点击「安装或更新服务端」。
   - 安装后立即生效，不需要重启 WorldServer；原有普通邮件功能不受影响。
   - 如需卸载，点击「卸载服务端整理与回收通道」即可恢复原邮件过程，并保留已记录的审计历史。
5. 将包含 `hangar_manager` 的客户端包或增量包分发给玩家（完整框架包已自带，也可用 Manager 的**「导入功能扩展包」**单独导入）。

## 玩家设置

玩家通过服主提供的客户端包或更新获得本 Mod，或关闭游戏后在 Manager 中点击**「导入功能扩展包」**导入独立包：

1. 打开 **SDGO Mod Manager**，在顶部**「当前目录」**选择客户端，进入左侧**「游戏功能」**。
2. 确认「机库整理与回收 · 客户端」开关已开启，点击「设置」。
3. 按需要修改偏好（亦可在游戏内「重复兑换」页面直接切换）：
   - **「每种机体至少保留份数（台，1–20）」**（`KeepCopies`，`1–20`，默认 `2`，游戏内按钮「保留: N台」）：每种机体编号至少保留多少台。
   - **「包含高等级未锁机体（优先保留最高等级）」**（`IncludeHighLevel`，默认关闭，游戏内按钮「含高等级: 关/开」）：开启后可纳入未锁定的高等级重复机体，优先拆解低等级保留最高等级；已锁定/出击/舰队/租赁机体仍受保护。
   - **「回收后整理机库」**（`SortAfterExchange`，默认开启）：兑换完成后自动整理可移动机体。
4. 点击「保存设置」，然后重启客户端生效。

## 游戏内使用

### 一键整理

1. 进入游戏内「机体管理」页，点击 **「一键整理」**。
2. 整理期间页面会显示「正在服务器整理」，若在扫描或连续兑换批次过程中需要中止，可点击 **「停止整理」**（停止后续扫描或分批兑换请求；已发出的单次服务端整理请求仍会在约 1 秒内完成刷新）。
3. 服务器按 `S/A/B/C` 等级、子等级、机体编号、获得时间和实例编号排序全部机体（只调整槽位，不改动锁定、出击、舰队、租赁或培养数据），完成后页面当场刷新为新顺序，无需重新登录。

### 重复兑换

1. 在「机体管理」页点击 **「重复兑换」**。
2. 点击 **「预览换 GB」** 或 **「预览换经验胶囊」** 查看可兑换清单。
   - 同一机体编号统计为同一种机体（不同涂装也算同一编号；想留下的涂装或机体请先锁定）。
   - 锁定、出击、舰队、租赁及已培养的机体永远不会被选入兑换。
3. 核对清单后点击 **「确认兑换」**，再次确认提示后点击 **「再次确认兑换」**（必须二次确认才会执行）。
   - **GB 批量回收**在服务端单次事务内完成：清单过期或任一笔失败都会整体回滚；成功后被兑换的机体会当场从页面消失，GB 余额同步更新，**无需重新登录**。
   - **经验胶囊回收**沿用原生逐台拆解流程，结果同样当场生效，**无需重新登录**。如需提前停止，随时点击 **「停止后续请求」**（已确认完成的拆解不会回滚）。
   - 在第二次确认前点击 **「返回机库」** 或离开该页，会取消本次预览并恢复原生按钮。

## 奖励预览规则（`units.tsv`）

客户端读取 `sdgo/mods/hangar_manager/units.tsv` 仅用于预览显示（最终发放仍以服务器 `tbl_UnitGradeInfo` 和原生拆解为准）。表中明确写出的机体编号优先；由 `unit_catalog` 导入的自定义机体只要原生等级能唯一匹配本表中的奖励规则，也会自动补入预览。

`units.tsv` 格式示例（制表符分隔）：

```tsv
# unit_id	rank	subrank	GB	item_category	item_amount	name	item_name (UTF-8)
10001	2	2	600	2220008	5	Gundam	经验胶囊 200 (Full)
10002	3	2	1200	2220008	9	Full Armor Gundam	经验胶囊 200 (Full)
```

## 技术细节

- **导出规则与独立脚本安装：** 服主可通过只读脚本从数据库导出最新的基础预览表：`python export_hangar_rules.py --server-ini "D:\Server\StoreServer.ini" --output units.tsv`（需 `pyodbc`，或传 `--snapshot` 读取 JSON）。独立包也可关闭客户端后执行 `powershell -ExecutionPolicy Bypass -File install_hangar.ps1 -GameDir "D:\Games\SDGO"`（加 `-RefreshRules` 更新规则表）。支持客户端为 `GOnline-54BE1568-00C97000`。
- **协议与当场刷新：** 整理和 GB 批量请求借用原生邮件发送 `0x0891`（345 字节），服务端从自身会话派生账号并写入回执。World 的 `CRequest::ReqSendMsg` 同步执行后返回 `0x06AD`（已提交）或 `0x079F`（被拒绝）。客户端从 `hangar.packet_prehandler` 复制回包，通过原生 `REQ_UNIT_SLOT_PAGE` `0x04FF`（调用 `sp_GetUserUnitPage_V2`）逐页读取 `0x08F2` 并交给 `CUnitInfo::SyncFullData` 写入，再用 `hangar.slot_clear` 清理空槽，最后重发 `0x06B3` 等待 `0x05C1` 重建出击机体记录与 GB 余额后重绘页面；若未能确认同步则保持原缓存并提示重新登录。
- **容量越界防护与 SQL 审计：** 整理事务只更新 `tbl_UserUnits.UserUnitSlotNumber`，并将已登记容量按 6 格档位补到容纳现有机体的最小值（上限 `6000`），避免旧方式导入机体超出 `24 + ExpandSlotCount` 时导致原生登录槽位写入越界。安装服务端通道时还会加入跨账号删除防护触发器：禁止单条 SQL `DELETE` 删除多个 `AccountNumber` 的机体，并在同一事务中将允许删除的完整原始机体行、UTC 时间及受限长度的 SQL 会话/应用/主机信息写入专用审计表。
- **道具回收协议：** 沿用原生拆解 `0x06D2`（19 字节，奖励选择 `1` 为 GB、`2` 为道具）和详情 `0x078B`（14 字节），按 `UserUnitNumber` 逐台处理。
- **批量拆解遮罩保护（`1323.uir`）：** 监控 `CServiceModalIndexingPopup::InitUnitDestroyDlg` 与 `OnUIEvent`，在确认窗未能压栈或提前返回时自动隐藏异常残留的黑色 `BGIcon` 遮罩层。
- **开发者设置（`mod.ini`，打开「开发者选项」后可见）：** `RequestIntervalMs`（`150`，`50–10000`）、`ReplyTimeoutMs`（`10000`，`1000–60000`）、`MaxSlots`（`6000`，`1–65535`）、`RulesFile`（`units.tsv`）。
- **构建与测试：**
  ```powershell
  cmake -S . -B build/hangar -G "Visual Studio 17 2022" -A Win32
  cmake --build build/hangar --config Release
  ctest --test-dir build/hangar -C Release --output-on-failure
  ```
  原生鼠标回放需配置 `-DSDGO_HANGAR_NATIVE_HOST="D:/Games/SDGO/GOnline.exe"` 并运行 `hangar_native_input_replay`。
