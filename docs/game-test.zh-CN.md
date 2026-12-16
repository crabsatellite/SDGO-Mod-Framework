# 原生 GameTest

[English](game-test.md) · [返回功能目录](../README.zh-CN.md)

开发用可选 Mod，默认关闭。测试在真实客户端和服务端进程内执行，通过正常业务请求与真实服务端通信。外部运行器负责准备独立客户端副本、启动进程并收集 JSON 与 JUnit XML 结果，不操作桌面。

| mod | 运行在 | 负责 |
|---|---|---|
| `game_test_client` | 客户端 | 在测试客户端主线程执行原生业务断言、场景驱动与帧／状态观察 |
| `game_test_server` | BattleServer | 为显式测试任务被动记录战斗生命周期、HP 损失与死亡回执 |
| `appearance_probe` | 客户端 | 在隔离 `appearance` 场景中核查原生机体外观页面、保存与实际绘制 |

## 目录

- [快速开始](#快速开始)
- [无需登录的 FPS 参数验证](#无需登录的-fps-参数验证)
- [隔离原生后端与运行策略](#隔离原生后端与运行策略)
- [战斗与 AI 场景](#战斗与-ai-场景)
- [页面、商城、扭蛋与机体场景](#页面商城扭蛋与机体场景)
  - [原生记录所有权与正常退出](#原生记录所有权与正常退出)
- [录制与演示素材](#录制与演示素材)

## 快速开始

测试使用本地已有的原生测试环境：独立的客户端副本、原生服务端和原生 SQL 数据库，与正式服完全隔离，不用 Docker。并发冲突时复制测试环境并配置独立端口与原生 SQL，完成后删除整个任务副本。普通测试绑定已有账号与机体；测试程序和数据库副本只留在本地。

仅安装或启用本 Mod 不会开始测试，也不改变日常游玩。SDGO Mod Manager 中展示的 `game_test_client` 开发设置由 `tools/game_test.py prepare` 按每次测试任务自动写入并绑定哈希，无需在玩家客户端手动修改。

每个场景按“发起请求 → 等待真实回包 → 断言状态”执行，不伪造机库、房间、机体记录或服务端回包。缺少步骤、断言失败、未处理原生异常和超时都会判为失败。

构建所需目标后，用已安装对战 AI 的正常客户端作为只读模板，并确保隔离服务端已启用 `pvp_ai`：

```powershell
python tools/game_test.py prepare --client-template D:\Games\SDGO --stage build/stage/Release --run-dir build/gametest/pvp --mode-sequence 1,3,9
python tools/game_test.py run --run-dir build/gametest/pvp --timeout 3600
```

回执输出在运行目录的 `receipts/report.json` 与 `receipts/junit.xml`。

- 仅首次创建持久测试账号配置时在 `prepare` 后加 `--create-test-account`；后续运行直接复用。
- 对同一 `run-dir` 追加 `--reuse-client` 可在确认进程已停止、文件完整后复用客户端并生成新运行 UUID（需在开发环境安装 `Send2Trash`，旧任务移入回收站）。被其他任务引用的只读归档基线不可复用。
- 切换已停止客户端到另一已有测试账号时，同时指定 `--reuse-client --rebind-existing-account --account-profile <已有账号配置>`（须声明 `registered` 或 `existing_account` 且无注册重试，服务端观察器同步绑定新驾驶员 ID）。
- 传入生成的默认机体时，在准备或复用期间使用 `--unit-presets <配套发布目录>`（在程序就绪后、运行哈希封存前更新预设分区；不要改写已封存或运行中的客户端）。
- Windows 上若上一局 PID 的完整映像路径不可读，会通过系统原生程序名核对是否已重用给不同程序；确认是其他程序才允许复用，身份不明或仍与游戏同名则拒绝修改。

## 无需登录的 FPS 参数验证

构建 `game_test_client`、`fps_limit`、`sdgo_core`、`d3d9_shim` 与 `sdgo_data` 后，以正常客户端为只读模板运行矩阵：

```powershell
python tools/game_test_fps.py --client-template D:\Games\SDGO --stage build/stage/Release --work-dir build/fps-runs --results-dir build/fps-results
```

矩阵使用 GameTest 后台桌面、真实 D3D9 设备、静音 Miles 驱动与回环网络策略，停在原生登录页，不读取账号配置并清空副本的已保存登录资料，依次对照「禁用 Mod、配置 160」与启用后的 30、60、120、160。可通过 `--target-host`、`--login-port` 指定兼容测试后端（不会创建账号或提交凭据）。默认整轮超时 600 秒（可用 `--timeout` 覆盖，不改变采样窗口）；后台进程使用 Windows 正常优先级以防 CPU 满载时饿死加载与计时采样。

每轮读取真实应用的 FPS 字段与计时器间隔，再以独立 `QueryPerformanceCounter` 测量原生更新和成功 D3D9 `Present` 频率（连续三段、每段三秒）。逻辑更新须保持原生 60 Hz 的 80–110%，不随渲染上限提高；成功 `Present` 须为正值、平均不超过启用上限的 110%，且最小间隔符合限速周期（允许 0.5 ms 与周期 10% 中较大值的调度误差）。正式 Mod 观察接口独立确认目标与周期（30 FPS 须真正触发等待；禁用对照无渲染上限断言；低于上限按实测记录）。

运行器导出报告、原生事件与后台回执并确认进程退出后删除所属副本。单档验证也可使用 `game_test.py prepare --fps-cap 160`（或 `--fps-mod-disabled` 对照）后 `run`。完整对战回归可对已有账号准备命令加 `prepare --fps-gameplay-cap 160`：观察到真实 AI 移动后，核对 60 Hz 逻辑更新及高于 60 FPS 的实测渲染，随后完成正常战斗、结算与返回。

### 整局帧时间和 AI 查询诊断

- `LogNativePacketIngress=1` 为随机机体测试开启原生包入口诊断（默认 `0`；登录恢复组件占用该入口时保持关闭）。
- 安静对战将成功的原生 D3D9 `Present` 间隔记录到 `sdgo/gametest/present-timings.bin`。战斗结束后运行 `python tools/game_test_frame_times.py --run-dir <已准备目录>` 核对 PID、序号、QPC 间隔、p50/p95/p99、卡顿次数与结束尾段。
- `BattleAiPerformance=1` 记录逐机被动活动；`LogDecisions=1` 包含 AI 查询耗时；`GeometryBoundsAudit=1` 对拟裁剪碰撞盒执行原生谓词并在首处差异记日志（审计局仅查正确性，不得计入性能对照；性能对照须保持阵容、AI 数、帧率上限、后端拓扑与宿主负载一致，并排查 AI 是否发呆）。
- 可选 `pvp_ai_performance_fixture` 与 `room_random_performance_fixture` 仅在显式 GameTest 服务端会话中固定初始随机种子，输出至 `performance-fixtures`，严禁装入玩家包、正式服务端或 Release 包。

## 隔离原生后端与运行策略

### 复用本地原生后端

`tools/game_test_backend.py serve` 启动已配置的本地测试服务端及其独立原生 SQL 实例（不用 Docker，不每次重试还原库）。`backend.json`、`private.json` 与实际 SQL 文件必须绑定同一测试副本，启动前会核对存活 SQL 进程与物理文件路径。

启动前，复制的 SQL 启动器将 `.mdf`/`.ndf`/`.ldf` 数据库文件操作限制在带标记测试根目录内（核对原生 NT 文件操作、目录链接真实目标与硬链接数，拒绝仅改注册表的重定向助手，保留 Windows 证书缓存访问）。首次复制迁移使用 `start --master-only --relocate-from <带标记源测试根目录>` 将旧 DATA 路径映射为新副本 DATA 同名文件而不打开旧库，停止后再正常启动并逐项验证物理目录路径属于新副本。保持任务副本独占、仅在源引擎停止时复制数据文件，且禁止通过 SQL 执行外壳命令。

单独构建 x64 helper 并测试文件 I/O 隔离：

```powershell
cmake -S tools/native_sql -B build/native-sql -G "Visual Studio 17 2022" -A x64
cmake --build build/native-sql --config Release
ctest --test-dir build/native-sql -C Release --output-on-failure
```

构建服务端 stage（`winmm_shim`、`sdgo_core`、`sdgo_data`、`pvp_ai`、`game_test_server`），以 `127.93.0.1` 为例：

```powershell
python tools/game_test.py prepare --client-template D:\SDGO-Test\client --stage build/stage/Release --run-dir build/fps-probe --target-host 127.93.0.1 --login-port 5001 --fps-cap 160
python tools/game_test_backend.py serve --work D:\SDGO-Test\server --client-run build/fps-probe --stage build/stage/Release --startup-xml D:\SDGO-Test\server\ServerStartUp\ServerStartUp.xml --lifetime 1800
```

选中的 Store／Chat／Agent 先于 Battle、World 最后启动。启动客户端前须等待各 Battle 输出 `Table Download OK.. Time Procedure Ready..` 与 `backend_ready`（仅 TCP 端口开放不足以说明表加载完成）。认证服务端观察器还需 `serve --host-pilot-id <实际原生驾驶员 ID>`。仅改客户端场景可复用就绪后端；更新服务端候选 DLL 后重启所属服务，结束时停止：

```powershell
python tools/game_test_backend.py stop --work D:\SDGO-Test\server
```

停止后核对进程已退出；保留共享 test、原生 SQL、已有账号与公共资产；通过测试的临时记录与并发副本移入回收站，失败诊断保留至排查完成。

### 后台桌面、静音与网络隔离

测试默认使用独立后台桌面，副本内 BGM、音效、语音全静音并独立核验（Miles WaveOut 主音量为零）。专用图形线程通过单一不可见、不可激活代理窗口创建真实 D3D9 设备，真实游戏页面留在后台桌面且禁止全屏。若锁屏导致输入桌面不可读，FPS 与本机直连 PvP 改验 `WinSta0\Default`（只允许同进程唯一隐藏图形代理，并将输入桌面状态记为未知）。逻辑测试配置关闭原生后处理并将五项特效设为零；画质与后处理另在可见客户端测试。

默认 `--network-policy direct` 仅在测试副本关闭继承路由、仅绑定回环（默认 `127.0.0.1:5001`，可用 `--target-host` / `--login-port` 修改）并在登录前核对实际 TCP 对端；专门测试 FRP 路由时显式传入 `preserve`。非本机静音测试须提前配置专用防火墙权限，绝不触发提权弹窗。同机直连对战在测试进程内将本机 hostname 解析为回环地址以匹配回环 UDP 套接字，不修改系统 DNS。

### 账号配置与引导准备

默认复用 `%LOCALAPPDATA%\SDGO-GameTest\account.ini` 或 `--account-profile` 指定文件；仅显式 `--create-test-account` 首次创建且不覆盖已有配置。登录后机库分页先在原场景等待原生初始化标志与完整库存扫描完成再进入机库；新账号引导包含昵称、新手测试退出、首次抽取与必要确认。

账号准备范围（`--bootstrap-only`、`--battleship-only`、`--gift-requests-only`、`--deck-only`）不计为对战通过：

- 领舰走原生教学；`--deck-only` 从 `[deck] unit_uid0`..`unit_uid3` 读取四台真实持有机体并等待原生 Save／GoOut 回包。
- `--gift-requests-only` 从 `[gift] body0`..`body3` 或 `page0/position0` 指定已有收件昵称的正常邮件命令并等待独立服务端处理回执，不直接写库存或发币。

开发者也可通过 [`game_test.h`](../include/sdgo/game_test.h) 在原生主线程注册按帧驱动的测试。

## 战斗与 AI 场景

### 常规对战、房名指令与 AI 诊断

`--mode-sequence 1,3,9` 依次测试普通、死亡竞赛与队长模式（建房、真实开局、AI 状态断言与正常结束返回）。Grid（`6`）与 Tag（`7`）切入 VS 频道并只读核对账号已有战舰编队（1–4 台不重复已有机体、有效旗舰且不超过 10 原生点数）。

常用对战参数与可选观察开关：

- `--ai-difficulty Hard --expected-ai 7` 封存原生难度指令；`--ai-layout allied --expected-ai 6` 测试 5 友方 AI 对 1 敌方 AI（需新观察会话以适配房名长度）。`--ai-pool-level 1`–`5` 配 `--expected-ai 1` 选定机体池（不可与难度覆盖同用）。
- `--expected-ai 7 --ai-allies 0 --random-teams` 测试非对称随机真人分队对 7 名敌方 AI。
- `--expected-ai 7 --ai-allies 3 --ai-policy fill` 或 `--ai-allies 0 --ai-policy enemy`（可配合 `--ai-teams coop` 或 `versus`）验证 `!ai fill`、`!ai enemy` 与同队规则，组合后的原生房名须控制在 20 字节内。
- `--same-room-rematch` 验证结算返回后真人保留房主并在同房间完成第二局（核对每次结算全部 AI 槽位清除及服务端两轮完整生命周期）。
- `--play-unit-uid <uid>` 在页面、对战或任务前通过原生机库切换出击机体；`--random-loadout` 测试 `!rand`。
- `--battle-map <MapNo>` 配合 `--client-package` 与 `--include-mod map_catalog` 选择导入对战地图；`--launch-pad-witness` 被动验证传送台飞行（真人须实际触碰传送台）与 `match_ai` 转发的 AI 传送通知。
- `BattleAiBehavior=1` 要求必杀受击恢复、移动射击与远距追敌；`BattleAiActivity=1` 检查逐机索敌与行动（拒绝面对可见敌人连续 10 秒中立发呆）；`BattleAiDeaths=1` 记录原生死亡身份；`BattleAiTeleport=1` 要求 AI 真实瞬移、位置变化、血量保留且未发销毁请求。

### 玩家战斗与必杀技探针

普通合作任务中，`BattlePlayerCombat=1` 绑定实际任务 generation、房间、认证驾驶员与已解除控制冻结的本机玩家施加映射移动、开火与锁定输入。将 `BattlePlayerWeaponSlot` 设为 `0`–`2`（默认 `-1` 保持当前武器）会触发换武器并要求真实弹药消耗；该开关也适用于多客户端协调会话中的各角色。

`BattlePlayerSpecial=1` 配合 `BattlePlayerCombat=1` 与 `BattlePlayerWeaponSlot=-1` 作为声明夹具测试必杀技：当存活敌方 AI 进入必杀射程（至少 300，一分钟无目标放宽为两倍）后将本机 `CUnit+0xBC8` SP 槽填至 30000（唯一写入的游戏数值），经原生选槽绑定后发动必杀直到 OC 客户端 Mod 记录伤害计算（最多尝试 10 次，6 秒绑定／20 秒计算上限）。服务端开发夹具 `oc_special_server_probe`（`tests/oc_special_server_probe.cpp`，仅在标有 `TEST-ONLY.txt` 的副本通过 `game_test_backend.py serve --oc-special-probe <build>/Release/oc_special_server_probe.dll` 挂载）在 `0x4C3AEA` 检查 `0x04BE` 前填满房主 SP 槽。

`prepare --oc-special` 将其封存进包含必杀点（第 `5` 项）、指定 `--play-unit-uid` 与 7 敌 0 友 AI（`--expected-ai 7 --ai-allies 0`，不可与 `--room-switch`、`--random-loadout` 或变形探针同用）的 `--oc-allocate` 战斗中：`--oc-room` 时 `oc.special` 核对 `min(携带值, 7950 - DamageSize)` 及各位置伤害公式，不带 `--oc-room` 时验证保持原生；`oc.stats` 核对攻击（`2`）／防御（`3`）属性增量与 169 上限。

### 任务烟雾场景

`--mission-mode 5` 或 `8` 注册任务烟雾测试（频道与任务准入、建房、开局、三名 2 级友军、移动、索敌与原生战斗观察；不包含通关、结算或主动退出）。显式导入任务可传入 `--mission-ai-count 0` 在无友军时观察敌方 NPC（房名省略 `!ai`，不发 `!ai0`；关卡变更时须显式传配套 `--client-package` 并核对 revision，敌方伤害须有以真人为目标的原生 HP 损失／死亡回执）。

### 原生定向变形路径

`prepare` / `reuse_prepared` 接受 `unit_transform_steps=1..16` 与已有出击机体 `play_unit_uid` 进行完整普通对战（与阿普萨拉斯及通用双形态往返选项互斥；在观察清单封存 `UnitDirectedTransforms` 与 `UnitTransformSteps`）。观察器从真实记录 `+316` 字段推导下一步身份，在玩家存活时触发原生变形请求，等待预期 actor 定义与释放的移动模式，再检查映射移动与主武器攻击；拒绝时不补弹药而等待正常冷却，并通过 `match_ai` 只读事件接口记录变形回包／通知错误字及 actor 与注册表目标。

加载器仅在 `[run] id` 与 `SDGO_GAME_TEST_RUN` 匹配时保留密封候选程序，防止普通 Manager 更新覆盖测试输入；验证启动更新本身时，将 `SDGO_GAME_TEST_LAUNCH_GATE` 也设为同一运行编号以走真实 Manager 流程。

### 多客户端协同对战

- **导入任务双人协战：** 为两个不同已有账号准备 `--friends-only --mission-mode 5 --mission-game-mode-id <任务编号> --mission-ai-count 0`，启动后运行 `tools/game_test_mission_coop.py --host-run <房主运行目录> --peer-run <队友运行目录> --output <报告.json> --external-confirmation`（外部隔离输入确认任务邀请弹窗；可选 `MapGateProbe` 只读门板碰撞与 HP）。
- **好友战役：** `--friends-only` 开启受限会话，由 `tools/game_test_friends.py campaign --client-template D:\Games\SDGO --stage build/stage/Release --work-root build/friends/campaign --asset-baseline build/friends/passed-bootstrap --target-host <已核验回环地址>` 驱动。
- **多客户端对战：** 为每个不同已有账号准备静音 `--friends-only` 目录（客户端装 `match_ai`，后端装 `pvp_ai` 与被动观察器，至少 2 名真人与 1 名 AI）：

```powershell
python tools/game_test_multiplayer.py --host-run build/cohort/host --peer-run build/cohort/peer1 --peer-run build/cohort/peer2 --human-pilots 101,102,103 --server-events D:\SDGO-Test\server\Server\BattleServer4\sdgo\gametest\server-observer-events.jsonl --output build/cohort-result.json
```

客人切换频道入房并走完真实三维 Ready 后房主开局。`--rounds 2` 在同一房间完整再打一局（要求新 Ready 请求及两次 12 槽清理）；`--slow-peer-pilot <客人ID> --slow-peer-seconds 12` 仅在首次开局前暂停指定客人进程 1–25 秒以验证延迟处理。

- **服务端被动报告：** 运行 `tools/game_test_server_report.py --run-dir build/gametest/pvp --events <server-observer-events.jsonl> --host-pilot <角色ID>`（多个 Battle 时重复 `--events`）输出 `receipts/server-report.json`。

## 页面、商城、扭蛋与机体场景

### 机库、保管库与目录页面

- `--pages-only`：核查登录后的机体管理、库存回读、两种兑换预览与取消（有候选时不提交；不计为对战通过）。
- `--pages-only --page-group hangar`：只读机库校验；加 `--hangar-sort` 测试「一键整理」当场刷新（不重登）；加 `--hangar-confirm-gb`（仅任务自有或恢复数据，会真实拆机）确认一批多于 `KeepCopies`（默认 2）的未锁定 1 级重复机体 GB 兑换。
- `--pages-only --page-group storage_gift`：先确认领取保管库当前页签全部分页，再核对 `[gift_origin]` 中 `gifted_uid`（显示赠送者与日期栏）与 `plain_uid`（无赠送栏）。`--capture-native-frames` 在每个通过的页面用例后保存两帧原生画面到 `visual/`。
- 扭蛋目录检查读取五张原生目录表，核对 9301 列表与确认框数据源货币及收藏机价格（不购买），并验证副官、AI、扭蛋、机库、保管库与服务端 6000 格扩容 Mod；开发者观察开关另支持 `VerifyActivityCapsuleFixes`（核对活动机列表/确认框修复）与 `NewcomerDamageWitness`（记录新手保护局内减伤见证）。

### 商城与收藏限额检查

- `--pages-only` 传入 `--shop-assertions` 与 `--shop-display` 检查现货名称、永久／租赁标签、购买与赠送预览取消以及查询（打开搜索页点击 `FilterBtn`，仅点 `AllSerchRadio` 不算成功）。
- 授权一次购买（`pages.shop.purchase`）须在断言文件使用 `Schema=1`、`Scope=OwnerPurchaseAssertions`、单个启用商品、当前实际选项与匹配 revision，配已登记账号和 IPv4 直接回环连接，并另留 SQL 前后差异及重登持久化证据。
- 验证收藏扭蛋限额拒绝时，使用 pages-only 的 collection-draw 场景并在观察组件中设置 `CollectionExpectedStatus=6040`，启动前在隔离库准备好已用尽限额（核对真实拒绝、无奖品且钱包／限额／领取箱不变；成功抽取保留默认 `0`）。
- **多机型扭蛋矩阵（`--capsule-draw <spec.json>`）：** 配合 `--pages-only` 与 `--network-policy direct` 及已登记回环账号传入封存 JSON（`schema: 1`、`mode` 为 `fixed`/`coin`/`custom`/`activity`/`multipull_fixed`/`multipull_coin`/`multipull_activity`、`machine_id`，币机另配 `coin_machine_id`），逐类驱动原生 `buying`、`ccBuy`、活动确认框或 `ModCapsuleTenBtn` 十连面板并核对服务端 ACK 与结果关闭（`pages.capsule.draw.<mode>`）。

### 发布前本地基础玩法 Gate（`tools/game_test_release_gate.py`）

每次发布正式版前在本地隔离回环环境执行完整基础玩法验收（远程 GitHub CI/CD 仅跑离线构建与契约测试，严禁放入客户端、服务端或测试库）：

```powershell
python tools/game_test_release_gate.py `
  --gate-config <release-gate.json> `
  --client-template <client-template> `
  --stage build/stage/Release `
  --run-dir build/gametest/release-gate `
  --account-profile <account.ini> `
  --target-host 127.0.0.1 `
  --login-port 5001
```

若交由脚本托管隔离后端启停，可补充 `--backend-work`、`--server-stage`、`--startup-xml` 与 `--host-pilot-id`。Gate 要求所有子项全部通过（覆盖 `fixed`、`coin`、`custom`、`activity`、`collection_draw` 与各十连扭蛋机、一次性真实商城购买 `pages.shop.purchase`、任务游玩 `--mission-mode` 以及多模式 PvP `--mode-sequence 1,3,6,7,9`），并输出 `release-gate-summary.json` 及各步 `report.json` / `junit.xml` 存证。

### 导入机体、动作截图与获取方式

`prepare` / `reuse_prepared` 的 `unit_scenario` 配合 `pages_only=True` 与 `play_unit_uid=<已有机体 UID>`（封存前可传入 `unit_package` 或 `capsule_package=<Manager 部署根目录>`）：

- `{"schema": 1, "capture_frames": True}`（可选加 `"portraits": True`）：测试图鉴列表、详情、变形切换与关闭。
- `{"schema": 1, "presentation_target": <机体 ID>, "detail_only": True}`：仅测试图鉴列表、详情与关闭，用于获取文案验收。
- `"acquisition": {"kind": 1, "machine_id": ..., "unit_id": ...}`（`1` 固定、`3` 自定义）：打开真实模型预览但不购买。
- `"collection_preview": True`（可选加 `"activity_target": {"machine_id": ..., "price": ..., "currency": ...}`）：打开收藏／活动确认但不购买；显式追加 `"activity_draw": True` 与 `"reward_pairs": [[类别, 数量], ...]` 最多执行一次 Buy 回调。

### 登录后提前切换页面和房间

- `unit_scenario={"schema": 1, "early_navigation": "catalog"}`（可选 `capsule`、`room`、`management` via `UnitBtn`）在登录／onboarding 后用第一个可用原生控件切换页面，核对目标加载与真实返回房间列表（`room` 须进入并离开真实三维等候室）。
- `early_navigation_before_inventory` 严格在原生 `CUnitInfo+0x20` 尚未置位时点击（错过窗口即失败），随后观察真实分页收齐、目标就绪与正常返回。
- 配合 `room_join_title`（另一 Host 客户端已建并持续广告的 1–20 字节 ASCII 房名）与 `early_navigation_before_inventory: "room"` 覆盖库存未完时入房（延后 `0x0734`、原始 `0x0550` 处理器、房间 ID 一致、app18 访客模型、原生 leave 返回 app6）。
- `management` 在库存未完期间每 100 ms 重试至多 200 次；`management_destination`（`my_room`、`capsule`、`shop`、`mission`）在首批分页到达后点击，设 `before_first_inventory_page: true` 则在首包请求发出、游标仍为零时点击。

### 设计图合成

`unit_scenario` 传入 `schema: 1` 与 `blueprint: {recipe_id, book_uid}`（可选 3–5 个 `{unit_id, uid}` `materials`，跨页自动翻页选择）测试原生图纸与材料选择；追加 `synthesize: true` 与 `output_unit_id` 会通过确认框消耗隔离账号的图纸与材料（`0x09AD` / `0x07C9`），另需 SQL 前后读回与重登持久化确认。

### 原生目录编号占用

`unit_scenario` 传入 `native_id_probe: {ids: [...], witness_unit_id: ..., require_absent: true}`（最多 3072 个 `1`–`9999999` 不重复编号），在验证见证机体后只读查询全局 map 并将结果写入 `native-id-occupancy.json`（不要与设计图、姿势、获取或扭蛋范围混用）。

### 原生记录所有权与正常退出

独立封存范围 `native_record_lifecycle: {ids: [...]}` 在静音隔离的 `pages_only` 运行中观察 1–16 个精确记录，随后向所属窗口发送 `WM_CLOSE` 并返回原消息循环等待正常退出。两条原生 final-release 分支（退出码 `0` 或 `1`）都必须具备完整析构收据，匹配封存目录字节、五类不重叠所有权地址与每个地址恰好一次释放（不覆盖技能／浮游激活、战斗、变形、死亡与重生清理）。

### 长房名回归

复用本地原生测试后端时运行 `prepare --room-titles-only --include-mod room_titles`（后端需启用配套 `room_titles` Agent／Battle Mod），在真实登录后检查普通、AI、队伍和任务建房及三维等候室改名。每个输入通过 Win32 `EDIT` 的 `WM_CHAR` 消息写入 21 个 ASCII 字符、超过 20 字的中文和 128 字符标题并读回游戏编辑框文本（若延迟好友聊天初始化清空共用输入框，取消重开并重测，最多两次），验证取消重开、原生离房与服务端确认完整标题，最后用长房名 AI 房开战至 `GAME_MAIN`；内联改名向原生输入查询发送一次 `Enter` 或 `Esc`，旧式二维队伍／协作弹窗保留离线 C++／布局／协议回归。

### 机体外观页面

`--pages-only --page-group appearance` 配合 `appearance_probe` 与配套外观组件检查原生入口、服务端读取、编辑器显示与取消（启用真实保存用例前须准备已有测试机体和纹章库存）。隔离 `appearance_probe` 还支持 `SDGO_APPEARANCE_RGB_TEST=1` 与 `SDGO_RGB_ENTRY_TEST=1`（检查原生入口、页签切换、RGB 编辑与取消且不保存草稿）、`SDGO_SURFACE_DEMO_DIR`（进出动画帧）、`SDGO_SURFACE_NATIVE_STICKERS=1` / `SDGO_SURFACE_NATIVE_THREE=1`（真实鼠标消息检查 1 或 3 个贴纸槽保存）以及 `SDGO_SURFACE_EXPECTED_DESIGN`（新进程重载一致性比对）。

### OC 道具与 EX 入口回归

构建可选 `oc_item_list_probe`，运行 `--pages-only --page-group oc_items --play-unit-uid <已有机体 UID>`：`SDGO_OC_EX_INPUT=1` 通过原生鼠标命中测试打开右侧 Ex、能力确认、取消并关闭（需已到 EX 的机体与既有修改器，不发送技能修改包）；`SDGO_OC_RETAINED_CARD=1` 使用符合挑战条件的机体与七张既有成功卡核对保留卡显示并取消（不消耗道具）。

## 录制与演示素材

- **可见有声录制：** 构建 `game_test_audio`，`prepare` 加 `--visible --sfx-only` 后运行 `python tools/game_test_record.py --run-dir build/gametest/pvp --output D:\Videos\SDGO-GameTest`（静音 BGM、保留音效，每场通过战斗最多录 25 秒，自动清理失败／静音／黑屏片段）。
- **静默后台录制：** 启动前设置 `SDGO_GAME_TEST_RECORD_DIR`，通过该目录的 `record.on`（第一行为片段名，可选第二行限定进程路径关键字）启停；在 `Present` 前以最高 60 FPS（`SDGO_GAME_TEST_RECORD_FPS`）拷贝真实后台缓冲，写出 `<片段>_<pid>.raw` 与 `.idx`（用 `python tools/game_test_recording.py convert <片段>_<pid>.idx --out clip.mp4 --fps 60`，`--size 1920:1080` 转换），或设定 `SDGO_GAME_TEST_RECORD_FFMPEG` 直接输出 `<片段>_<pid>.mkv`（`SDGO_GAME_TEST_RECORD_ENCODER` 可覆盖默认 `-c:v libx264 -preset veryfast -crf 16 -pix_fmt yuv420p`）。
- **录像检视选项：** `prepare --review-footage` 在保持隐藏静音的前提下保留模板后处理并在 1920x1080 下运行；`BattleReviewCamera=1`（`BattleReviewCameraSeconds` 默认 6；`BattleReviewPilot=0` 轮流看 AI 或与指定测试玩家交替）用于镜头跟随，不做任何断言。

### 页面功能短片

隔离后端就绪后运行：

```powershell
python -m tools.game_test_release_demo --run-dir build/gametest/hangar --output build/review/hangar
```

工具跟随 SDK 的 `case_begin`/`case_end` 事件以最高 12 FPS 录制 MKV（已完成的读取／预览页保留 3 秒供检视，单段上限 20 秒）。裁剪掉账号名和部署信息后转为 WebP（`ffmpeg -i capture.mkv -t 12 -an -vf "fps=12,scale=900:-2" -c:v libwebp_anim -quality 76 -loop 0 demonstration.webp`），嵌入对应 Mod 的中英文文档并登记到 `docs/feature-demos.json`。
