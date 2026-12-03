# 长房名：原生限制与扩展架构

原版程序在客户端发送、服务端存储和房间信息回包中均按 20 字节处理房名，任务与对战都受影响。只放宽输入框或把单个 AI Mod 的常量改大无法穿过中间封包，因此长房名由 `room_titles`、`room_titles_agent` 与 `room_titles_server` 三端协同扩展。日常安装和使用见[长房名](room-titles.zh-CN.md)。

## 原生 20 字节限制

以下地址来自对 `GOnline.exe`、`BattleServer.exe` 的静态分析，二进制身份和 14 个检查点见[静态检查记录](investigations/room-title-static-audit.json)。

| 层 | 路径 | 已观察到的原生行为 |
| --- | --- | --- |
| 客户端 | 普通及 AI 对战建房 `0x008CF460` / `0x008CFF70` | 原生 `0x525` 请求，固定 `0x50` 字节；标题长度在 `+0x12`、内容在 `+0x13`。成功回包 `0x918`、`0x3CE1` 字节，房间编号在 `+6`，属于 Battle 域。 |
| 客户端 | 队伍建房 `0x008D42D0` | 从 `self+0x50` 的窗口查找 `GameRoomNameEdit`，转为窄字符串，以 20 字节复制到 `0x640` 请求；发送长度固定为 `0x53`。 |
| 客户端 | 任务建房 `0x009EE1A0` | 选择任务模式 5/8，读取房名，先截到 20 字节，再构造同类 `0x640` 请求。 |
| 客户端 | 任务设置 `0x0084C300` | `CServiceCooperateRoomSetting` 的确定按钮与 Enter 路径都调用此函数；标题长度截到 20，发送 `0x9ED`、`0x3E` 字节请求。 |
| 服务端 | 大厅房间创建 `0x004FDB70` | 标题长度写入 `WaitRoom +0x53`，从请求 `+0x13` 向房间 `+0x54` 固定复制 20 字节。 |
| 服务端 | 战斗房间设置 `0x004BEC60` | 标题长度写入 `WaitRoomEx +0x79`，向 `+0x7A` 固定复制 20 字节。 |
| 服务端 | 战斗房间改名 `0x004DCA40` | 同样写入 `+0x79`，向 `+0x7A` 固定复制 20 字节。 |
| 服务端 | 房间信息构造 `0x004F60F0` | `0x004DD120` 通过跳转桩调用这里，向 `0x91F` 房间信息包固定复制 20 字节房名。 |
| 原有读取方式 | `coop_ai` | 任务开始时经用户到大厅房间的映射读取 `WaitRoom +0x53/+0x54`；原生只保留 20 字节。 |
| 原有读取方式 | `pvp_ai` | 从战斗房间 `WaitRoomEx +0x79/+0x7A` 读取标题；原生只保留 20 字节。 |

客户端任务设置的类型对应关系由原版 RTTI 和 vtable 核对：`CServiceCooperateRoomSetting` vtable `0x00E9DE8C`，按钮处理 `0x00852AE0`、Enter 处理 `0x00852F30`，两者都调用 `0x0084C300`。普通建房 `CServiceMakeRoom` 的 vtable 为 `0x00EA6414`；AI 建房 `CServiceMakeRoomAI` 为 `0x00EA6484`（先加载隐藏窗口，在首次状态 3 更新后缓存 `self+0x54` 的房名框）。队伍建房 `CServiceMakeRoomMatchmaking` 为 `0x00EA64F4`（初始化 `0x008E4700`）；`0x00EA3CD4` 为只选规则的 `CServiceMakeRoomSetting`。服务端改名函数 `0x004DCA40–0x004DCDAD` 反编译可见 `_strncpy(room + 0x7A, request + 8, 0x14)`。

“20 字节”不等于“20 个中文字符”：原版客户端调用转换函数时传入代码页 `0x36A`（874），实际多字节长度还受运行期代码页影响，而扩展字段统一使用 UTF-8。

## 已实现的扩展架构

协议与状态封装在共享私有库 `mods/room_metadata/common`，由 `room_titles`（客户端）、`room_titles_agent`（Agent）与 `room_titles_server`（对战服）三个功能 Mod 落地，复用已认证的游戏连接，不新增端口、HTTP 服务或数据库表：

- **容量上限：** 支持最多 `128` 个 Unicode 标量且 UTF-8 不超过 `512` 字节的房名。
- **短标题兼容投影：** 原生结构与旧报文仍保留不超过 20 字节、不会切断多字节字符的短标题投影；扩展元数据单独附带完整 UTF-8 标题与修订号。
- **RTMD 尾标与 Agent 剥离/还原：** 客户端在建房/改名/列表协商封包后附加 `"RTMD"`（`0x444D5452`）尾标；`room_titles_agent` 在原生分派前剥离尾标让原路径认证玩家身份，再在转发时还原尾标。
- **房间生命周期绑定：** 服务端元数据键包含服务实例 epoch、房间域（任务大厅 `WaitRoom` 与战斗房间 `WaitRoomEx` 各自独立编号池）、创建 generation 与修订号；校验房主身份、UTF-8 合法性与控制字符，拒绝过期修订或跨房间修改，房主转移保留标题，销毁时清理。
- **模式 5/8/10 与转场：** 完整覆盖模式 5/8 手动建房/设置以及模式 10 自动建房（在建房 ACK 上完成能力协商，见[原生 UI 证据](investigations/room-title-native-ui.md)）；任务转战斗按核对后的来源房主复制完整标题，不靠截断名或同号猜测。
- **消费端同步与兼容性：** `coop_ai`、`pvp_ai`、`room_random` 通过 `include/sdgo/room_titles.h` 读取服务端已确认的完整标题，未装扩展时自动回退原生短标题。房名提交未确认前客户端阻止开战，避免界面与实际规则不一致；未装 `room_titles` 的客户端只看到短标题，旧服务端遇到超长房名会在客户端阻止提交并提示原因。

## 重跑静态检查

`tools/audit_room_title_limits.py` 仅使用 Python 标准库，输入均由调用者指定：

```powershell
python tools/audit_room_title_limits.py --client D:\SDGO\GOnline.exe --battle D:\Server\BattleServer.exe --out title-audit.json
```

工具先校验完整 SHA-256，再经 PE section table 将 VA 映射到文件偏移并比对 14 个锚点；遇到不支持的二进制直接失败，不猜测新地址，输出文件已存在时拒绝覆盖。
