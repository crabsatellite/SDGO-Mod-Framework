# AI 机体清单（独立附加包）

English: [ai-catalog.md](ai-catalog.md) · [返回功能目录](https://github.com/crabsatellite/SDGO-Mod-Framework/blob/master/README.zh-CN.md)

`ai_catalog` 把服主数据库中可出击的玩家机体加入 `coop_ai` / `pvp_ai` 的 `LV1–LV5` 随机机体池。服主生成一份配套目录，安装到所有参战 `BattleServer` 和客户端；玩家照常使用原启动器进入游戏。

本附加包依赖现有的 AI 功能（任务需要 `coop_ai` + `mission_ai`，PvP 需要 `pvp_ai` + `match_ai`），只扩充随机池（例如 `!ai e2 a1 lv2` 从扩充后的 LV2 池抽取 2 敌 1 友），不新增选机界面，也不改变原生 AI 模式 11/12 的名单。可与[长房名 Mod](https://github.com/crabsatellite/SDGO-Mod-Framework/blob/master/docs/room-titles.zh-CN.md)和[房名组合指令](https://github.com/crabsatellite/SDGO-Mod-Framework/blob/master/docs/room-commands.zh-CN.md)配合使用。

## Manager 操作步骤

打开 SDGO Mod Manager 左侧的「AI 机体清单」：

1. **配置目录与位置**：展开顶部「第一步：设置配置文件与游戏／服务器路径」（已配置时显示为「工作目录与配置文件路径（点此修改）」），填写：
   - **「游戏服务器配置文件（WorldServer.ini，用于读取机体表）」**：Manager 直接从数据库读取目录表。
   - **「配套客户端目录」**：Manager 从中读取客户端机体和 NPC 表。
   - **「生成目录」**、**「配套 Mod 包或框架 stage 目录」**（导出玩家包时使用）、**「客户端安装目录」**与 **「BattleServer 安装目录」**。
   - *（隐藏开发字段）*：打开左下角**「开发者选项」**后才会显示**「目录表 JSON 来源目录（二选一）」**、**「已解包的配套 gdrs 目录」**、**「服主机体分级规则 JSON（可选）」**与**「上一版 catalog.json（更新时使用）」**。
   点击「保存位置设置」。
2. **检查并生成目录**：
   - 点击「检查目录」，只输出核对报告，不生成安装包。
   - 点击「生成配套清单」，在输出目录生成可安装的客户端与服务端目录，并记录 `catalog.json` 编号分配账本。
   - 更新时务必保留 `catalog.json`（Manager 会自动沿用上一次生成的版本，或在开发字段指定「上一版 catalog.json」），避免复用已下线机体的旧 NPC 编号。切勿把某位服主生成的目录提交到公开仓库。
3. **安装到服务端与客户端（需重启生效）**：
   - 先关闭目标客户端与所有参战的 `BattleServer` 进程。
   - 分别点击「安装到所选客户端」和「安装到所选 BattleServer」（每个参与扩充 AI 房间的 `BattleServer` 都需要安装）。
   - 重新启动服务端和客户端后生效。
4. **导出玩家更新包**：
   - 点击「导出玩家更新包」，下载 `SDGO-AI-catalog-client.zip` 分发给玩家。
   - 服务器与所有参战客户端必须使用同一次生成的目录，并同时启用或关闭；未安装本附加包的客户端不要加入扩充 AI 房间。

## 分级规则与自定义 JSON

默认只收录 `tbl_Units` 中 `SallyReady=1` 且 `HP > 0` 的可出击机体，按等级分组：`C→LV1`、`B→LV2`、`A→LV3`、其他 `S→LV4`、`SS/SR→LV5`。

若要排除特定机体、手动调整池等级或指定原生 NPC 模板，打开左下角**「开发者选项」**后，在**「服主机体分级规则 JSON（可选）」**中指定规则文件。格式可参考仓库中的 `backend/ai_catalog.rules.example.json`：

```json
{
  "exclude": [10001],
  "levels": {"10002": 3},
  "templates": {"10002": 3604001}
}
```

- `exclude`：从所有 AI 随机池排除的机体编号列表。
- `levels`：指定某台机体放入 `1`–`5` 中的哪一级随机池。
- `templates`：为机体指定客户端与服务端**同时存在**的原生 AI NPC 模板编号（未指定时，系统按武器类型、等级和 HP 自动选择脚本）。

注意：`ai_catalog` 不是模型或机体导入器，填入不存在的编号不会凭空生成机体。修改规则后先点「检查目录」确认无缺项，再点「生成配套清单」并重新安装两端。

## 玩家安装与开关

玩家须先安装配套框架与 AI 功能（`coop_ai` / `pvp_ai`），关闭游戏后把 `SDGO-AI-catalog-client.zip` 解压到 `GOnline.exe` 同级目录，运行一次：

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File .\Install-AiCatalog.ps1
```

安装脚本只补齐本 Mod 所需的符号定义并备份原文件，遇到冲突会拒绝覆盖。之后照常用原启动器进入游戏，玩家无需 Python。

本附加包默认关闭；在 Manager 切换开关后重新启动对应客户端和 `BattleServer` 即可（不支持对局中热卸载）。关闭后，`coop_ai` / `pvp_ai` 自动恢复各自原有的 `LevelN` 配置。

## 技术细节

### 命令行工具（可选）

不使用 Manager 时需要 Python 3.10+（`--source` 为解压后的独立包根目录，源码环境可用 `build/catalog/stage/Release`）：

```powershell
python .\backend\ai_catalog.py --db-export "D:\Example\OwnerData\GOnlineGame" --client-gdrs "D:\Example\OwnerData\gdrs" --generate --out ".\my-roster"
python .\backend\install_ai_catalog.py install --role server --target "D:\Server\BattleServer1" --source "." --catalog ".\my-roster\server\sdgo\mods\ai_catalog\catalog.bin"
python .\backend\install_ai_catalog.py install --role client --target "D:\Games\SDGO" --source "." --catalog ".\my-roster\client\sdgo\mods\ai_catalog\catalog.bin"
python .\backend\export_ai_catalog.py --source "." --catalog ".\my-roster\client\sdgo\mods\ai_catalog\catalog.bin" --out ".\players.zip"
```

更新时加 `--previous-catalog ".\my-roster\catalog.json"` 并使用新输出目录；不加 `--generate` 只输出 `audit.json` 与 CSV 规划。也可用 `--connection-env SDGO_SQL_CONNECTION` 从环境变量读取 ODBC 连接串（需 `pyodbc`）。`install_ai_catalog.py` 还支持 `disable`、`enable`、`uninstall`、`recover` 与 `--host-exe`。

### 运行时机制、逆向与构建测试

- **支持宿主**：`GOnline-54BE1568-00C97000` 与 `BattleServer-548A891D-0046C000`。运行时不连接数据库，不写 `tbl_NpcData` / `tbl_UnitNpc`，不修改加密游戏包。
- **服务端（`battle.build_ai_pilot`）**：仅在构造扩充 AI 时提供额外 NPC 记录与私有机体副本，并在异常后恢复线程上下文。`BattleServer.exe` `0x00485720` 会依次查找 NPC 与机体及其武器／技能引用，因此两端数据必须一致。
- **客户端（`grid.load_npc_table`）**：`FUN_00414090` 依次加载机体表（`0237/0242/0243/0244/0246/0245`）与 NPC 表（`0020/0105/0128/0162/0198/0222`），`FUN_004230D0` 解析 598 字节 NPC 记录并跳过安全级别非零的条目。由于原生创建函数会内联查树而不走 `grid.find`，本 Mod 通过游戏自身分配器调用 `grid.make_node`、`grid.insert_node` 和 `grid.register_record` 将记录注册进原生树与校验表。NPC 记录布局详见[任务 AI 僚机](https://github.com/crabsatellite/SDGO-Mod-Framework/blob/master/docs/coop-wingmen.zh-CN.md#增加更多僚机机体)。
- **不使用 INI 单行配置的原因**：完整等级池写成单行 `LevelN=` 会超出 `coop_ai` / `pvp_ai` 的 1024 字节 INI 缓冲区，因此改为通过可选 provider 桥接提供。
- **构建与测试**：`cmake --build build/catalog --config Release` 后运行 `python tools/package_ai_catalog.py`；测试涵盖 `test_ai_catalog.py`、CTest `ai_catalog_integration`、`ai_catalog_native_test`（服务端）和 `ai_catalog_client_map_test`（客户端）。
