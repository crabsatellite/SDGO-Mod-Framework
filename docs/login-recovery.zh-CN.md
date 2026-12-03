# 异常断线登录恢复

[English](login-recovery.md) · [返回功能目录](../README.zh-CN.md)

解决异常断线后重登被判“账号已在线”拒登，以及客户端长期停在登录等待画面的问题。

| mod | 运行在 | 负责 |
|---|---|---|
| `login_recovery` | WorldServer | 清理旧会话后通知旧 Agent 退出，并在同一请求内重试一次认证 |
| `login_recovery_client` | 客户端 | 登录连接中断或无进展时有限自动重连，并在结束时恢复登录输入框 |

## 修复了什么问题

异常断线后重新登录时，原服务器可能因为旧会话尚未清理而提示“账号已在线”，客户端也可能一直停在登录等待界面无法继续操作。

- 服务端 `login_recovery` 在原生登录已验证身份并清理旧会话后，先通知旧 Agent 连接退出，再在同一请求内重新执行一次原生认证。
- 客户端 `login_recovery_client` 在登录无进展或断线时调用游戏原生重连流程，最多自动重试 3 次（每阶段最多等待 15 秒，退避 1／2／4 秒，总预算 90 秒）。遇到起昵称等交互界面会暂停计时；密码错误、封禁或明确拒绝会立即停止重试；按 `Esc` 可随时取消。恢复结束后会重新还原登录输入框，方便重新登录。

正常登录、密码错误、封禁、库存、货币以及无关网络故障均保持原处理。客户端只在本次尝试期间于进程内存中暂存用户名与密码摘要，成功、取消或退出时立即清除，绝不写入磁盘或日志。

## 安装与生效

两部分均为无需配置的自动修复，在 SDGO Mod Manager 的**「修复归档」**中显示为**「自动生效」**：

- **`login_recovery`（`异常断线登录恢复`）：** 将配套框架服务端文件安装到 WorldServer 并重启 WorldServer。
- **`login_recovery_client`（`登录等待自动恢复`）：** 玩家随服主提供的客户端包或更新获取，重启客户端生效。

排查问题需要临时关闭时，点击**「显示开发信息」**关闭对应开关并重启相应宿主。

## 日志与排错

- **WorldServer：** `native authenticated old-session recovery active` 表示修复已启用；`retrying authentication once in the same request` 表示触发了恢复重试（不等于后续登录必然成功）。日志不记录密码或登录封包。
- **客户端：** `native reconnect` 与 `native retry request` 记录恢复动作；`interactive native login page restored` 表示登录输入控件已恢复；`native login completed into usable lobby/hangar` 表示已实际进入大厅或机库。
- 若仍反复登录失败，请检查原生登录返回码及 Agent 连接；宿主版本不匹配时修复不会启用。

## 技术细节

`WorldServer-548A86E3-0010C000` 上的 Hook 位于重复会话分支验证身份并调用 `ForceDisconnetUserDB` 之后，在再次认证前先发送原版 8 字节 `0x1F4B` Agent 退出通知（避免新会话获准后又被旧退出通知踢下线），使用请求局部单次重试保护与 x86 `thiscall` 并保持寄存器和 FP/SIMD 状态不变。

客户端在重连前丢弃旧连接排队回包并阻止重复提交覆盖当前身份，在重新开放登录输入前显式通过原生请求接口移除 `REQ_LOCAL_LOGIN_USER`（原生超时只打时间戳而不解除请求锁）。界面就绪判定要求归属新初始化的 Gate 且真正进入大厅或机库，不以单条认证回包或过渡期旧控件为准；频道选择进入就绪的 VS、任务或战队页面时暂停计时，Gate 与频道对象生命周期保持分离。
