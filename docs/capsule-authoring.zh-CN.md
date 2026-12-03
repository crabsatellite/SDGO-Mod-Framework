# 扭蛋机配置与初始化工具

[返回扭蛋机编辑器](capsule-catalog.zh-CN.md) · [开发者说明](capsule-display-fix.zh-CN.md)

本页记录扭蛋机配置与初始化的命令行接口、服务端数据表映射和运行打包机制。日常新建、改价、裁切头像和安装请直接使用 SDGO Mod Manager 的[扭蛋机编辑器](capsule-catalog.zh-CN.md)。

工具仅处理配置与奖品选择，扣费、发货与失败补偿继续走原生链路；生成的可分发包不包含数据库连接口令、玩家存档或本机绝对路径，玩家安装器也不需要 Python。

## 原生配置与数据表

工具只读取目标服务端的定义表与原生存储过程，不读取账号、仓库或抽奖记录。固定机完整客户端定义位于 `gdrs/0033.gdt`，自定义定义与候选项分别位于 `gdrs/0154.gdt` 和 `gdrs/0155.gdt`。

| 用途 | 服务端配置 |
|---|---|
| 普通机价格、开关 | `tbl_MachinePrice` |
| 普通机原始权重 | `tbl_MachineDice` |
| 普通机预生成序列、初始化状态 | `tbl_CapsuleList1`、`tbl_CapsulePrime`、`tbl_MachineList` |
| 代币变体 | 对应的 `tbl_CoinMachine*`、`tbl_CoinCapsule*` |
| 自定义机价格、8 格限制 | `tbl_CustomCapsuleList` |
| 自定义候选项、权重、累积、加价、重置 | `tbl_CustomCapsuleInfo` |

- **固定机模板与抽样**：普通机保留宿主精确等级排列（如 `A/B/C/C/C/CR`、`AR/A/A/A/A/A`、全 A、全 B 等），槽位稀有度以原生 `Prob1` 为准。既有未改动奖池保留 `native_sequence`；修改固定机奖池（单改名称或价格不切换）后自动切换为 `independent_weighted` 独立权重抽样，需两端同步更新。
- **自定义机候选**：6 个基础格（基础格 4–6 限普通 C）与 2 个扩展格与候选数量相互独立；基础价、逐候选附加价、扩展卡消耗与 S/A 累积概率均完整保留。

## 初始化来源分析

初始化以只读配置快照与本地客户端为输入，按以下步骤推算可获取路线：

1. 根据客户端实际目录与服务器开关识别有效普通／代币／自定义奖池（排除隐藏旧机台）。
2. 通过 `tbls_StoreItems → tbls_SubItems.f_categoryNumber → tbl_ItemCategory.RefIndex` 追踪商城真实物品（租赁机不作永久合成材料）。
3. 设计图须同时具备配方记录、图纸物品来源与全部材料来源（多配方按 OR、单配方材料按 AND 迭代求固定点）。
4. 纳入已配置的任务前置链与已连接的结算掉落池；变形形态不计作额外材料机，排除训练记录及不可出击形态。
5. 先补齐低等级根节点再重算配方并裁剪冗余种子，实现确定性的极小包含覆盖（非全局最少机台数）。

自动补齐保留既有机台内容与权重，新 ID 避开已有与退休编号。命中六格模板的机体进入新增固定机；C/B/A 已确认导入根形态可按 `slot_rules` 加入自定义普通槽，SR 与无配方 SS 继承同档原生参数（普通 S 与有配方 SS 不自动加入）。混合池默认沿用所选模板价格，仅显式传入 `--price` 时统一覆盖新建机台价格。

## 位置与 PNG 取景约束

- **列表显示位置**：原生固定机每页 8 台且按 `0033` 倒序显示，修改顺序或下架会改变后续页码，请以每次编译生成的 `placements.json` 与 Manager 位置徽标为准。
- **头像 PNG 与取景**：支持单帧 PNG（最大 2048×2048、4 MiB，总计不超过 32 MiB），取景框固定 `163:64` 比例避免拉伸。图像字节、SHA-256 与像素坐标内嵌在配置中，目前开放已验证原生框样式的 A/B/C 系列；S/SR/SS 沿用现有资源。

## 技术细节

### 命令行初始化与增删改查

开发或批处理环境可使用 Python 3.10+、Pillow 与 `pyodbc`（需本机 SQL Server ODBC 驱动）。导出目录必须为新目录，失败时不覆盖已有快照：

```powershell
python tools/export_capsule_snapshot.py --server-ini "D:\Server\StoreServer.ini" --output "D:\CapsuleConfig\snapshot"
python tools/init_capsules.py inspect --snapshot "D:\CapsuleConfig\snapshot" --client "D:\Games\SDGO" --output "D:\CapsuleConfig\baseline"
python tools/init_capsules.py initialize --snapshot "D:\CapsuleConfig\snapshot" --client "D:\Games\SDGO" --output "D:\CapsuleConfig\initial"
```

目录增删改查（固定机必须 6 格且正整数权重和为 1000；删除为下架并保留 ID 与历史）：

```powershell
python tools/init_capsules.py catalog list --file catalog.json
python tools/init_capsules.py catalog show --file catalog.json --id 7901
python tools/init_capsules.py catalog create --file catalog.json --id 10501 --payload machine.json
python tools/init_capsules.py catalog update --file catalog.json --id 7901 --payload changes.json
python tools/init_capsules.py catalog delete --file catalog.json --id 7901
python tools/init_capsules.py catalog list --file catalog.json --kind custom_machines
python tools/init_capsules.py catalog validate --file catalog.json
python tools/init_capsules.py catalog export --file catalog.json --output bundle
```

### 运行时安装与测试

- **校验与回滚**：客户端与服务端共享 `catalog_revision`，安装器核对可执行文件哈希、资源清单与数据库权限，备份被替换文件（保留其他 Mod 与已有 `sdgo.ini` 设置），遇到非本 Mod 符号冲突时拒绝安装；SQL 失败时回滚事务并还原客户端文件。
- **客户端与服务端边界**：客户端 Mod 仅拦截经校验的 6 张共享扭蛋 GDT 与专用资源覆盖（单次校验桥不影响其他文件），不改动原版游戏包；服务端生成 `install.sql`、`verify.sql`、`rollback.sql` 仅写入配置表与专用运行时表。
- **安装返回的 `package_path`**：包含 `player/`、`server/`、`semantic/` 与根 manifest；玩家关闭游戏后运行 `.\Install-Client.cmd -GameDir "D:\Games\SDGO"`（可先加 `-CheckOnly` 预检）。
- **自动化测试**：

```powershell
$env:CAPSULE_RUNTIME_HARNESS = "<构建目录>\Release\capsule_client_runtime_harness.exe"
python -B -X utf8 -m unittest discover -s tests -p "test_capsule*.py" -v
```
