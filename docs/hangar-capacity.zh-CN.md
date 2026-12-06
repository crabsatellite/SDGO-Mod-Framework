# 自动机库容量

[English](hangar-capacity.md) · [返回功能目录](../README.zh-CN.md)

`hangar_capacity` 是 WorldServer 服务端 Mod，在玩家登录读取机库容量前，按已有机体数量与预留空位自动扩充机库容量（默认下限 `1200` 格、预留 `240` 格余量、自动上限 `3600` 格，最高支持配置到 `6000` 格），并通过服务端原生分页与换槽入口支持 `1200` 格以上的显示与移动。

| 项目 | 说明 |
|---|---|
| 配置方 | 服主 |
| 生效位置 | WorldServer（`hangar_capacity`） |
| 作用 | 动态维持 `1200–6000` 格机库余量，支持分账号并发与超 `1200` 格分页/移动 |

## 开启步骤

1. 在 WorldServer 停止状态下安装包含 `hangar_capacity` 的服务端包（例如 `powershell -ExecutionPolicy Bypass -File install_server.ps1 -ServerRoot "D:\Server\WorldServer" -Role World`）。
2. 确认服务端 `<EXE名>.ini` 中已配置 `[DB Game] DBName`，且数据库账号具备容量表的读取、更新和空槽插入权限。
3. 打开 **SDGO Mod Manager**，在顶部「当前目录」选择该 WorldServer，进入左侧「游戏功能」。
4. 打开 **「自动机库容量 · World 服务端」** 开关（随包默认关闭）。
5. 重启 WorldServer 后生效。

## 行为说明

- **按持有数量动态扩容：** 每次请求机库容量前读取该账号现有机体数并按 6 格倍数补齐 `MinTotalSlots..MaxTotalSlots` 与 `HeadroomSlots` 所需的总格数；不同账号使用独立应用锁（`sdgo.hangar_capacity.account.v2.<account>`），互不阻塞，`tbl_UserUnitSlotNumberList` 仅在缺失时懒扩展。
- **只增不减：** 已有容量高于目标值的账号会保留原有更大容量；不创建或删除机体，关闭或卸载后也不缩容。
- **支持 1200 以上原生分页与移动：** 拦截 `COleGameDB::sp_GetUserUnitPage_V2`（`pageIdx >= 200`）与 `COleGameDB::sp_ChgUserUnit_Slot_V3`（目标槽位 `> 1200`），通过现有认证连接直接查询/换槽，不改动数据库原生存储过程源码。

## 技术细节

- **可调参数（`mod.ini` 与 Manager）：**
  - **「最低机库容量（格，1200–6000）」**（`MinTotalSlots`，默认 `1200`）
  - **「自动预留空位余量（格，0–1200）」**（`HeadroomSlots`，默认 `240`）
  - **「自动扩张上限（格，1200–6000）」**（`MaxTotalSlots`，默认 `3600`，最高 `6000`）
  - **「容量事务锁等待上限（毫秒，0 = 不等待）」**（`LockTimeoutMs`，默认 `1000`，`0–5000` 毫秒）
  - **「容量命令超时上限（秒，1–10）」**（`QueryTimeoutSeconds`，默认 `3`，`1–10` 秒；需满足 `LockTimeoutMs < QueryTimeoutSeconds * 1000`）
- **SQL 隔离测试与参考：** 先构建 `hangar_capacity_sql_emit`、`hangar_capacity_sql_test`、`hangar_capacity` 和 `sdgo_core`，再用本地 SQL Server Docker 镜像运行隔离测试（不读取真实 INI 或连接生产库）：
  ```powershell
  python tests/run_hangar_capacity_sql_test.py --build-dir "D:/Source/build" --config Release --work-root "D:/Source/buildwork/hangar-capacity-sql" --image "<本机SQL镜像>"
  ```
  1200 格边界、回包 ABI 与符号核对详见[原生证据](investigations/hangar-capacity-native.md)。
