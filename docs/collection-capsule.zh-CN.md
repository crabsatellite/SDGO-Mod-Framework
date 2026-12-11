# 收藏扭蛋

[English](collection-capsule.md) · [返回功能目录](../README.zh-CN.md)

在 SQL Server 2016 或更新版本安装或升级时，图鉴触发器直接读取当前会话的事务编号，游戏账号无需获得实例级监视权限。SQL Server 2014 继续使用原有的事务查询权限。

收藏扭蛋在游戏原生的 **`活动扭蛋机`** 页面新增一台独立可配置的活动扭蛋机，帮助玩家先补齐图鉴未解锁机体、再补回机库缺少的已解锁机体，全程不消耗玩家现有机体。

- **配置对象**：由服主在 **SDGO Mod Manager** 中配置价格、周期限额、海报与除外名单，并分发导出的 `player\` 玩家包；玩家只需安装玩家包即可直接在游戏内抽取。

## 两阶段抽取规则

默认每次消耗 **100,000 GB**，每账号**每周可成功抽取 15 次（可集中一次使用）**，按配置时区在每周一 `00:00` 重置。

每次抽取按两个阶段依次进行：

1. **第一阶段 — 先补图鉴**：从本账号尚未在收藏图鉴中解锁的合法永久基础/初始形态中抽取。
2. **第二阶段 — 图鉴满后补机库**：当全部符合条件的机体族都已解锁后，改为抽取已解锁、但当前永久机库和**保管库（礼物箱）**中都没有的机体。

在当前生效阶段内，服务端先按 **C 35% / B 30% / A 20% / S 15%** 抽取等级，再在该等级的候选机体中等概率抽取一台：

- 若某个等级在当前阶段没有候选机体，该等级退出本次抽取，其余等级按原权重重新归一（某等级机体数量多寡不改变该等级的总概率）。
- 不可独立持有的变形后形态不会作为奖品；抽中基础形态即可完整使用其整条变形链。
- **失败全额退款**：只有奖品成功提交至**保管库（礼物箱）**才扣减一次限额。当全部符合条件的机体都已解锁且均在机库或**保管库（礼物箱）**中（SQL `3` -> 线缆 `6039`）、达到周期次数上限（SQL `6006` -> 线缆 `6040`），或交付元数据/数据库发生异常时，均走原生失败路径全额退还预扣 GB（净扣款 `0`），并由 `ui_localization` 显示清晰的中文提示（「当前可抽取的机体已全部集齐（未扣费）。」／「本周期活动扭蛋抽取次数已达上限（未扣费）。」）。
- **图鉴获取说明**：当前可从收藏扭蛋抽到的基础形态，会在 **`机体一览`** 的「获得途径 → 完成品」中自动补充 **`收藏扭蛋（活动扭蛋页）`** 说明。

## 玩家游戏内使用指南

1. **安装玩家包**：关闭正在运行的游戏客户端，双击服主分发 `player\` 目录中的 **`Install-Client.cmd`**，选择包含 `GOnline.exe` 的游戏目录完成安装。（需要卸载时同样关闭客户端后运行 **`Uninstall-Client.cmd`**。）
2. **游戏内抽取**：正常启动游戏，打开 **`活动扭蛋机`** 页面，找到收藏扭蛋活动海报（Manager 与随包 `README.txt` 会标明实际页码与格号）。
3. **领取奖品**：抽中的机体作为永久 1 级初始形态进入原生**「保管库（礼物箱）」**。待领取奖品视同已解锁且已在手，领取前不会重复抽到；机库暂满时可腾出空位后再领取。

## 服主在 Manager 中的配置流程

打开 **SDGO Mod Manager**，展开左侧 **`服主工具`**，点击 **`收藏扭蛋`**。

### 1. 目录位置、价格与限额

1. 展开顶部**「第一步：设置配置文件与游戏／服务器路径」**（已配置时显示为**「工作目录与配置文件路径（点此修改）」**），填写**「目标 WorldServer 配置文件」**、**「配套客户端目录（本机安装目标）」**和**「配套完整框架包或服主工具包目录」**，并按需在**「活动海报底图 PNG（至少361×322，自动添加价格与次数）」**选择自定义 PNG 底图（留空使用随包默认底图），点击 **`保存位置设置`**。
2. 在「价格、限额与海报规则」区设置：
   - **`每次价格（GB）`**——默认 `100000`。
   - **`每周期成功次数（0 为不限次）`**——默认 `15`（`0` 为不限次）。
   - **`周期时区（UTC 分钟偏移，北京时间填 480）`**——例如北京时间 `480`，并选择**`次数重置周期`**（**`每周一重置`**、**`每日零点重置`** 或 **`不限次`**）。
   - 点击 **`保存价格与限额`**。注意：仅保存规则不会立即改变运行中的服务端，必须在下方重新生成并安装配套资源后才会同步生效。

### 2. 生成、检查与安装

在 **`生成、检查与安装`** 区按顺序点击按钮：

1. 点击 **`生成 / 更新配套资源`**。Manager 会保留客户端原有的普通与自定义扭蛋机，并把当前价格与次数印到活动海报上。
2. 关闭本机游戏客户端，点击 **`检查安装条件`**（只读检查目录、程序与数据库连接，不写入文件）。
3. 停止选定的 **WorldServer**，再分别点击 **`安装 / 更新目标 World`** 与 **`安装 / 更新本机客户端`**。
   *（若需要将旧版历史规则数据库升级到当前图鉴规则，可点击 **`更新为图鉴规则（无需重启）`** 原地升级 SQL，无需重启 World。）*
4. 重新启动 WorldServer，点击 **`导出玩家包`** 保存 `SDGO-CollectionCapsule-Player.zip` 并分发给玩家。

日后若想暂停活动机台而不清除已解锁图鉴与待领奖品，只需在 Manager 的 World 功能卡中关闭 **`收藏扭蛋 · World 服务端`** 并重启 WorldServer 即可。

### 3. 实时除外名单与图鉴说明

在 **`除外名单`** 区域：

1. 每行填写一个机体 ID，后面可附带备注（见下方示例）。**只要填写变形链中的任意一个形态**，整套机体都会从收藏扭蛋池中移出，且不影响普通扭蛋机、商城、已持有机体或**保管库（礼物箱）**中的待领奖品。
2. 点击 **`预览影响`** 查看将被移出的可抽机体与剩余数量（不写入数据库）。
3. 点击 **`保存除外名单`**。**保存后立即对目标 WorldServer 生效，无需重新生成资源，也无需重启 WorldServer。**
4. 保存时若本机客户端未运行，图鉴获取说明会自动同步；若当时游戏正在运行，关闭游戏后点击 **`同步图鉴说明`** 即可，随后照常发布服主内容更新送达所有玩家。

### 4. 登记后续导入的多形态机体

只有单个形态、不含变形链的导入机体在装好永久礼物元数据后会自动进入奖池。若导入了双向变形的多形态机体族，在机体数据已写入数据库后，点击底部 **`登记导入机体的初始形态`** 导入对应的 `sdgo.unit-family` JSON 文件，再重新生成配套资源。登记前可先把该机体加入除外名单隔离，避免影响其余机体抽取。

普通扭蛋目录与机体导入相关操作见[扭蛋目录](https://github.com/crabsatellite/SDGO-Mod-Framework/blob/master/docs/capsule-catalog.zh-CN.md)、[机体导入](https://github.com/crabsatellite/SDGO-Mod-Framework/blob/master/docs/unit-import.zh-CN.md)、[机体获得方式](https://github.com/crabsatellite/SDGO-Mod-Framework/blob/master/docs/acquisition-sources.zh-CN.md)和[统一 Manager](https://github.com/crabsatellite/SDGO-Mod-Framework/blob/master/docs/mod-manager.zh-CN.md)。

## 配置示例

### 除外名单示例

```text
10008 暂不开放
29012 活动限定
```

若填写了 `tbl_Units` 中不存在的 ID 或会导致可抽奖池为空，保存会被安全拒绝，数据库不做任何改动。

### 登记一个虚构双形态训练机

以下 `sdgo.unit-family` v1 示例仅声明元数据（假设虚构形态 `29011` 与 `29012` 已在双端合法安装且相互变形，只有 `29011` 为可独立持有的初始形态）：

```json
{
  "protocol": "sdgo.unit-family",
  "protocol_version": 1,
  "installable": true,
  "package_id": "example.training.two-form",
  "family": {
    "root_form": "base",
    "forms": [
      {"id": 29011, "key": "base", "transform_target": 29012},
      {"id": 29012, "key": "alternate", "transform_target": 29011}
    ]
  }
}
```

保存为 `family-a.json` 后通过 **`登记导入机体的初始形态`** 导入（或由命令行/机体导入器在同事务中注册）。示例编号仅供演示，请替换为实际已安装的形态编号（`protocol_version` 属于 `sdgo.unit-family` 协议，勿与客户端 `definitions.json` 的 `schema_version` 混淆）。

## 技术细节

- **分发边界**：服务端安装 `collection_capsule` 与 SQL schema；客户端使用共享六表 `capsule_catalog`（`SDGO_CAPSULE_REGISTRY_6TABLE_V2`、`SDGO_COLLECTION_ACQUISITION_V1`）。必须从同一次 `build-kit` 构建中配对分发 `server-package\` 与 `player\`。海报文案须同时体现两个阶段（建议短句：*“先补图鉴 · 图鉴满后补机库”*）。内部机台编号 `MachineID` 默认 `990001`（开发设置，须与 SQL 及客户端目录一致）。
- **最小图鉴解锁集合（`CatalogUnlocks`）**：因原生客户端图鉴按实时永久机库计算，Mod 维护最小 `(Account, UnitID)` 集合，基线来自 `TimeLimit=0` 且 `RunOut=0` 的现存永久机体与**保管库（礼物箱）**待领永久奖品，并在抽取、永久机体与礼物写入事务中同步维护，不记录抽取时间、来源或旧版 `Seen`/`Coverage`/`DrawLog`。
- **初始形态解析（`0220.gdt`）**：现有原生双向形态由客户端 `0220.gdt` 启用入口与六张机体表及服务端变形图核对得出（现有 28 组歧义家族均唯一解析，不硬编码）。导入族通过 `owner.collection_capsule.deployment.register_unit_family(db, declaration, in_transaction=True)` 写入。
- **除外名单与只读过程**：`owner.collection_capsule.exclusions.read(db)` 与 `replace(db, entries, dry_run=False)` 共用只读过程 `sdgo_collection_capsule.EligibleRoots`，同时服务抽取计算与图鉴说明生成。
- **命令行工具（`tools/collection_capsule.py`）**：

```powershell
cmake --build build --config Release
python tools/collection_capsule.py export --server-ini D:\SDGO\Server\World\WorldServer.ini --out D:\SDGO\CollectionCapsuleWork\public-snapshot
python tools/collection_capsule.py build-kit --snapshot D:\SDGO\CollectionCapsuleWork\public-snapshot --client D:\SDGO\Client --out D:\SDGO\CollectionCapsuleWork\collection-capsule-kit
python tools/collection_capsule.py install-server --package D:\SDGO\CollectionCapsuleWork\collection-capsule-kit\server-package --server-ini D:\SDGO\Server\World\WorldServer.ini --check-only
python tools/collection_capsule.py install-server --package D:\SDGO\CollectionCapsuleWork\collection-capsule-kit\server-package --server-ini D:\SDGO\Server\World\WorldServer.ini
python tools/collection_capsule.py register-family --server-ini D:\SDGO\Server\World\WorldServer.ini --unit-family D:\SDGO\UnitPackages\family-a.json
python tools/collection_capsule.py disable --server-ini D:\SDGO\Server\World\WorldServer.ini --machine-id 990001
```

- **开发测试**：

```powershell
python -m unittest discover -s tests -p "test_collection*.py" -v
ctest --test-dir build -C Release -R "^collection_capsule_offline$" --output-on-failure
```
