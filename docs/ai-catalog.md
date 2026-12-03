# AI unit catalog (`AI 机体清单`, separate addon)

[中文](ai-catalog.zh-CN.md) · [Back to the feature index](https://github.com/crabsatellite/SDGO-Mod-Framework/blob/master/README.md)

`ai_catalog` adds sortie-ready player units from the owner's database into the `LV1–LV5` pools of `coop_ai` and `pvp_ai`. The owner generates one paired catalog and installs it on every participating `BattleServer` and client; players keep their normal launcher.

It requires the existing AI features (`coop_ai` + `mission_ai` for missions, `pvp_ai` + `match_ai` for PvP). It only expands the random pools (for example, `!ai e2 a1 lv2` draws two enemies and one ally from the expanded `LV2` pool) and leaves native AI modes 11/12 unchanged. It also works with [extended room titles](https://github.com/crabsatellite/SDGO-Mod-Framework/blob/master/docs/room-titles.md) and [combined room commands](https://github.com/crabsatellite/SDGO-Mod-Framework/blob/master/docs/room-commands.md).

## Manager workflow

Open **`AI 机体清单`** (AI catalog) in SDGO Mod Manager:

1. **Setup locations**: Expand the top **`第一步：设置配置文件与游戏／服务器路径`** (Step 1: Set config file & game/server paths) / **`工作目录与配置文件路径（点此修改）`** (Working dir & config file paths — click to edit) card and configure:
   - **`游戏服务器配置文件（WorldServer.ini，用于读取机体表）`** (Game server config file, used to read unit tables): Manager reads the server unit tables directly from the database.
   - **`配套客户端目录`** (Matching client folder): Manager reads the client unit and NPC tables.
   - **`生成目录`** (Output folder), **`配套 Mod 包或框架 stage 目录`** (Paired Mod package or framework stage folder, used for exporting), **`客户端安装目录`** (Client install target), and **`BattleServer 安装目录`** (BattleServer install target).
   - *(Developer fields)*: Open **`开发者选项`** (Developer Options) in the bottom-left sidebar to reveal **`目录表 JSON 来源目录（二选一）`** (`db_export`), **`已解包的配套 gdrs 目录`** (`client_gdrs`), **`服主机体分级规则 JSON（可选）`** (`rules`), and **`上一版 catalog.json（更新时使用）`** (`previous`).
   Click **`保存位置设置`** (Save locations).
2. **Check and generate**:
   - Click **`检查目录`** (Check catalog) to run a dry-run audit without building an installable package.
   - Click **`生成配套清单`** (Generate paired catalog) to write the installable client/server catalog files and update `catalog.json`.
   - Always keep `catalog.json`: it preserves previously allocated IDs (including retired units) so later updates never reassign old NPC IDs. Manager automatically reuses the last generated `catalog.json` unless you point **`上一版 catalog.json（更新时使用）`** elsewhere.
3. **Install to targets (restart required)**:
   - Stop the target client and every participating `BattleServer`.
   - Click **`安装到所选客户端`** (Install to selected client) and **`安装到所选 BattleServer`** (Install to selected BattleServer). Repeat for each `BattleServer` that will run expanded AI rooms.
   - Restart the servers and clients so the updated catalog loads.
4. **Export for players**:
   - Click **`导出玩家更新包`** (Export player update package) to download `SDGO-AI-catalog-client.zip`.
   - All participating servers and clients must run the same catalog version and be toggled on or off together.

## Pools and custom rules

By default, only `tbl_Units` rows with `SallyReady=1` and `HP > 0` are included, grouped by rank: `C → LV1`, `B → LV2`, `A → LV3`, `S → LV4`, `SS/SR → LV5`.

To override which units enter which pools or bind a specific native NPC template, open **`开发者选项`** (Developer Options) and select your JSON file in **`服主机体分级规则 JSON（可选）`**. See `backend/ai_catalog.rules.example.json`:

```json
{
  "exclude": [10001],
  "levels": {"10002": 3},
  "templates": {"10002": 3604001}
}
```

- `exclude`: list of unit IDs to omit from all AI pools.
- `levels`: map from unit ID to target pool level (`1`–`5`).
- `templates`: map from unit ID to an existing native AI NPC template ID that exists on **both** client and server. (By default, the native AI script is chosen from weapon type, rank, and HP.)

**Note**: `ai_catalog` only indexes units that are already imported and sortie-ready in both the database and matching client—putting an unknown ID into `levels` does not create a unit or model. Run **`检查目录`** after changing rules, then **`生成配套清单`** and reinstall both sides.

## Player installation

Players need the matching framework and AI Mods (`coop_ai` / `pvp_ai`) installed first. Close the game, extract `SDGO-AI-catalog-client.zip` next to `GOnline.exe`, and run once:

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File .\Install-AiCatalog.ps1
```

The installer adds only the required symbols, backs up modified files, and refuses conflicts. Afterwards, launch the game normally. Players do not need Python.

To toggle the addon off, switch `ai_catalog` off in Manager and restart the affected client and `BattleServer` processes; `coop_ai` and `pvp_ai` immediately revert to their built-in `LevelN` settings.

## Technical details

### Command-line usage (optional)

Without Manager, the owner scripts require Python 3.10+:

```powershell
python backend/ai_catalog.py --db-export D:/Example/OwnerData/GOnlineGame --client-gdrs D:/Example/OwnerData/gdrs --generate --out my-roster
python backend/install_ai_catalog.py install --role server --target D:/Server/BattleServer1 --source . --catalog my-roster/server/sdgo/mods/ai_catalog/catalog.bin
python backend/install_ai_catalog.py install --role client --target D:/Games/SDGO --source . --catalog my-roster/client/sdgo/mods/ai_catalog/catalog.bin
python backend/export_ai_catalog.py --source . --catalog my-roster/client/sdgo/mods/ai_catalog/catalog.bin --out players.zip
```

Pass `--previous-catalog my-roster/catalog.json` and a new `--out` directory when updating. Omit `--generate` for an audit-only run. `--connection-env SDGO_SQL_CONNECTION` reads an ODBC connection string from the environment (`pyodbc` required). `install_ai_catalog.py` also supports `disable`, `enable`, `uninstall`, `recover`, and `--host-exe`.

### Runtime internals, hosts, and build/tests

- **Supported hosts**: `GOnline-54BE1568-00C97000` and `BattleServer-548A891D-0046C000`. Neither side modifies database tables or encrypted game archives at runtime.
- **Server (`battle.build_ai_pilot`)**: Supplies extra NPC records and private unit copies while constructing expanded AI pilots, restoring thread-local context across native exceptions. `BattleServer.exe` `0x00485720` looks up the NPC record and its unit (and weapon/skill references), so client and server data must match.
- **Client (`grid.load_npc_table`)**: `FUN_00414090` loads unit tables (`0237/0242/0243/0244/0246/0245`) and NPC tables (`0020/0105/0128/0162/0198/0222`), and `FUN_004230D0` parses 598-byte NPC records (skipping nonzero security levels). Because native creators look up NPCs inline in the tree instead of calling `grid.find`, `ai_catalog` registers generated NPCs into the native tree and integrity registry (`grid.make_node`, `grid.insert_node`, `grid.register_record`) using the game's allocator. See [co-op wingmen](https://github.com/crabsatellite/SDGO-Mod-Framework/blob/master/docs/coop-wingmen.md#adding-more-bot-units) for NPC record layout.
- **Why not INI `LevelN=`**: Writing a full pool on one `LevelN=` line exceeds the 1024-byte INI buffer in `coop_ai` / `pvp_ai`, so pools are served through the optional provider bridge instead.
- **Build & test**: `cmake --build build/catalog --config Release`, then `python tools/package_ai_catalog.py`. Tests: `test_ai_catalog.py`, CTest `ai_catalog_integration`, `ai_catalog_native_test` (server), and `ai_catalog_client_map_test` (client).
