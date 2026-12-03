# 好友列表修复

[English](friend-list-fix.md) · [返回功能目录](../README.zh-CN.md)

修复原生好友名单和聊天窗口中的离线好友消失、角色名过期或变成问号、无法对离线好友打开聊天窗口以及聊天窗口加载错误布局缺少输入框的问题。

| mod | 运行在 | 负责 |
|---|---|---|
| `friend_list_fix` | WorldServer | 返回完整好友名单与当前角色名，并在会员军衔缺失时从游戏角色资料补齐 |
| `friend_list_client_fix` | 客户端 | 恢复聊天布局、保留完整缓存好友名、汉化主页面右键菜单，并允许已确认的离线好友打开聊天窗口 |

## 修复了什么问题

原版游戏中，只要列表里有一位离线好友或缺少附加资料，整份好友名单就会在读取处截断；角色名常显示旧名或变成问号；离线好友无法打开对话窗口；聊天窗口还会错加载成零件交换界面而缺少输入框。

启用两部分修复后，离线好友、当前角色名与军衔都会完整显示，已确认的离线好友可以打开聊天窗口，聊天界面恢复输入框，主页面右上角 **USER LIST** 也提供中文右键菜单（服主开启[好友机体赠送](friend-unit-gift.zh-CN.md)时同样支持对已确认离线好友发起赠送）。

**本修复没有增加离线私信：** 对离线好友发消息仍返回原生错误 `0x1407`（不存在的名字为 `0x1406`），需要留言请使用游戏内置邮件。

## 安装与生效

两部分均为自动修复，没有需要配置的参数，在 SDGO Mod Manager 的**「修复归档」**中显示为**「自动生效」**（服务端为**「好友列表修复」**，客户端为**「好友列表与聊天界面修复」**）。安装后请重启 WorldServer，并用更新后的客户端重新登录（游戏每次登录只拉取一次好友名单）。

WorldServer 数据库要求：

- 数据库账号需要能创建 schema、存储过程并读取元数据，同时需要能读取原生 INI `[DB Game] DBName` 指定的游戏库以补齐缺失军衔（已有会员军衔优先；若游戏库不可读，仍通过会员库返回完整好友名单）。
- 角色名列支持 `nvarchar(20)` 至 `nvarchar(4000)`（含 `nvarchar(50)`）；短于 20、其他类型或 `nvarchar(max)` 仍不受支持。

排查问题需要临时关闭时，点击**「显示开发信息」**关闭对应开关并重启相应宿主。

## 日志与排错

| 日志 | 含义 |
|---|---|
| `friend list fix registered; owned SQL query initializes on the first list request ...` | 服务端已加载，首次请求名单时初始化 |
| `friend list policy unavailable; native database failure returned, retry is allowed` | 初始化失败，本次返回原生失败答复并允许后续重试 |
| `accepted offline friends may open the native conversation UI ...` | 客户端部分已加载 |

## 技术细节

客户端原聊天窗口请求了零件交换布局 `uirs/1364.uir`。`friend_list_client_fix` 仅在两个经签名核对的聊天调用点改用归档中已有的 `uirs/0553.uir`（零件交换界面仍用 `1364`），并在状态更新传来问号名字时保留已知完整名字，仅放行资料完整、关系已确认的离线好友，同时汉化主页面社区名单和聊天好友页的右键菜单。

WorldServer 原查询通过 `LEFT JOIN` 产生了 SQL `NULL`，而原生 OLE DB 行绑定未带状态缓冲区，遇到首条缺失记录即中止循环。`friend_list_fix` 借用 `[DB Member] DBName` 已认证会话，按角色名列的排序规则和代码页将 Unicode 编码为原生 ANSI 结果（兼容泰文默认排序库中的中文角色名），从 `[DB Game] DBName` 只读补全缺失的军衔编号与阶段，并在首次请求时于自有的 `sdgo_friend_list_fix` schema 下创建带所有权标记的查询副本（不改原 `dbo.sp_FriendsList` 与 5 参数／17 列契约）。详情见[客户端记录](investigations/friend-list-client.md)、[服务端记录](investigations/friend-list-server.md)及[英文测试命令](friend-list-fix.md#developer-tests)。
