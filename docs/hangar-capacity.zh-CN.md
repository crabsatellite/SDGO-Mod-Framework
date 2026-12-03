# 自动机库容量

[English](hangar-capacity.md) · [返回功能目录](../README.zh-CN.md)

`hangar_capacity` 是 WorldServer 服务端 Mod，在玩家登录读取机库容量前自动为新旧账号保障 **至少 1200 格** 机库。玩家使用原版客户端正常登录即可，不需要安装客户端 Mod、额外启动器或开放新端口。

| 项目 | 说明 |
|---|---|
| 配置方 | 服主 |
| 生效位置 | WorldServer（`hangar_capacity`） |
| 作用 | 玩家下次登录时自动将其机库容量保障到至少 `1200` 格 |

## 开启步骤

1. 在 WorldServer 停止状态下安装包含 `hangar_capacity` 的服务端包（例如 `powershell -ExecutionPolicy Bypass -File install_server.ps1 -ServerRoot "D:\Server\WorldServer" -Role World`）。
2. 确认服务端 `<EXE名>.ini` 中已配置 `[DB Game] DBName`，且数据库账号具备容量表的读取、更新和空槽插入权限。
3. 打开 **SDGO Mod Manager**，在顶部「当前目录」选择该 WorldServer，进入左侧「游戏功能」。
4. 打开 **「自动机库容量 · World 服务端」** 开关（随包默认关闭）。
5. 重启 WorldServer 后生效。

## 行为说明

- **下次登录生效：** 容量策略在客户端首次分配机库前触发。开启前已经在线的玩家将在下次重新登录时看到 `1200` 格，不会在在线会话中动态扩槽。
- **只增不减：** 已有大于等于 `1200` 格的账号会保留原有更大容量；本 Mod 不创建机体记录，不改写库存、货币或出击选择。之后关闭或卸载 Mod 也不会缩容。
- **上限说明：** 不支持超过 `1200` 格的自定义容量或在线动态扩槽。

## 技术细节

- **事务策略与原生公式：** 账号首次请求机库容量时，Mod 借用 WorldServer 已认证的原生数据库会话（不复制或记录凭据）执行事务：校验库名、表结构与原生容量过程参数后，在 `tbl_UserUnitSlotNumberList` 补齐 `1..1200` 空槽编号，并将不足 `1176` 的 `ExpandSlotCount` 提升到 `1176`（原生总容量为 `24 + ExpandSlotCount`）。
- **安全拒绝与回滚：** 检测到外层已有/隐式事务、两张容量表启用了 DML 触发器、扩容或空槽字段为 identity/计算列、或表结构不兼容时，会立即回滚并走原生数据库失败回包，确保同一账号可安全重试；日志不输出账号身份、SQL 文本或凭据。独立容量挂点避开军衔与新账号 Mod，并可与 `hangar_manager` 共存。
- **开发者设置（`mod.ini`，打开「开发者选项」后可见）：**
  - **「容量事务锁等待上限（毫秒，0 = 不等待）」**（`LockTimeoutMs`，默认 `1000`，`0–5000` 毫秒）
  - **「容量命令超时上限（秒，1–10）」**（`QueryTimeoutSeconds`，默认 `3`，`1–10` 秒；需满足 `LockTimeoutMs < QueryTimeoutSeconds * 1000`）
- **SQL 隔离测试与参考：** 先构建 `hangar_capacity_sql_emit`、`hangar_capacity_sql_test`、`hangar_capacity` 和 `sdgo_core`，再用本地 SQL Server Docker 镜像运行隔离测试（不读取真实 INI 或连接生产库）：
  ```powershell
  python tests/run_hangar_capacity_sql_test.py --build-dir "D:/Source/build" --config Release --work-root "D:/Source/buildwork/hangar-capacity-sql" --image "<本机SQL镜像>"
  ```
  1200 格边界、回包 ABI 与符号核对详见[原生证据](investigations/hangar-capacity-native.md)。
