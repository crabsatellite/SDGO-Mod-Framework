# Operator supplies, resources, and abilities

[简体中文](operator-assistant.zh-CN.md) · [Back to the feature index](../README.md) · [Pack and extension protocol](operator-pack-protocol.md)

![Operator management: change a display name and save the configuration draft](operator-manager-demo.webp)

Thanks to [幻羽未来 (Bilibili UID 564285)](https://space.bilibili.com/564285) for sharing the operator template used as a reference for this project.

The **`副官与能力`** (Operators & abilities) panel in SDGO Mod Manager configures operator display names, portraits (native, uploaded PNG, or imported pack), abilities, mutually exclusive post-battle item drops, free-for-all or product delivery, and shop draft defaults. Saving a draft, applying server definitions, installing client updates, activating the BattleServer ability runtime, and listing a product in the shop are separate actions.

The stock client has 46 baseline operators. You can create new entries from an existing operator or import `.opack` / ZIP packs carrying dialogue lines, two voice variants, seven sprite slots, and dependencies (skill/action template and resource fallback template can be chosen independently).

## Default supply officers

Initializing a workspace from a complete host snapshot includes **five permanent, free-for-all supply officers**. Once applied to the server, players receive them on normal login or when opening the operator page. Existing workspaces can add them via the [command-line tools](#command-line-tools), then apply to server and update clients. Existing managed customizations and disabled entries are preserved.

| ID | Default Chinese name | Drop pool per native trigger |
| --- | --- | --- |
| `60003` | 设计图补给官·希美 | 100% 1 random valid blueprint |
| `60013` | 经验补给官·瑞希 | 25% each of 4 EXP packs: 5000 EXP (2–10), 1000 EXP (5–15), 1500 EXP (8–12), 200 EXP (10–20) |
| `60018` | 装饰补给官·彩 | Stickers 40% (2–5), Paint 40% (2–5), Polish 20% (1) |
| `60025` | 强化补给官·惠 | 100% Upgrade Kit (10–30) |
| `60041` | 扭蛋币补给官·富美 | Preserves server's existing coin probability and quantity (e.g., 100%, 8 coins) |

All five can equip mission parts without altering their drop odds or quantities. They use fixed Chinese names (skipping the naming prompt; existing nicknames are backed up first), and existing holdings upgrade in place to permanent while keeping IDs, slots, and equipped state. Applied, enabled blueprint drop rules also contribute client data to [unit acquisition sources](acquisition-sources.md) once distributed via client updates.

## Manager workflow

1. **Setup locations**: Open **`副官与能力`** in Manager. Expand **`第一步：设置配置文件与游戏／服务器路径`** (Step 1: Set config file & game/server paths) / **`工作目录与配置文件路径（点此修改）`** (Working dir & config file paths — click to edit) and set:
   - **`副官工作区目录（留空则自动新建）`** (Operator workspace folder; leave empty to auto-create), **`配套客户端目录（含 GOnline.exe）`** (Matching client folder containing `GOnline.exe`), **`服务器 INI（如 WorldServer.ini；首次导入必填）`** (Server INI, e.g. `WorldServer.ini`; required on first import), **`服务端根目录（含 ServerStartUp，可选）`** (Server root containing `ServerStartUp`, optional), and **`已解压的配套框架包目录（可选，用于安装副官能力）`** (Extracted matching framework package folder, optional for installing operator abilities).
   - *(Developer fields)*: Open **`开发者选项`** (Developer Options) in the bottom-left sidebar to reveal **`副官快照目录（开发用）`** (`snapshot`) and **`副官客户端 DLL（用于导出）`** (`module_binary`).
   Click **`保存位置设置`** (Save locations). Credentials remain in the local INI and never enter player updates.
2. **Select, create, or import**:
   - Search and select an operator on the left, click **`＋`** to clone a new entry from it, or click **`导入副官分享包`** (Import operator pack) -> **`选择 .opack / ZIP`** (or **`从本机路径预览`**) to preview hashes, templates, missing dependencies, sprite frames, voices, abilities, and shop defaults, then click **`创建独立副官草稿`** (Create operator draft).
   - For a source-neutral packaging example, see [assemble a neutral sharing package](operator-pack-protocol.md#assemble-a-neutral-sharing-package).
3. **Edit appearance, abilities, drops, and delivery**:
   - Edit **`显示名称`**, **`技能 / 动作模板编号`**, **`启用此副官配置`**, or click **`更换头像`** to pick a native portrait, upload a PNG, or select an imported pack. Pack-backed operators can also click **`导出 .opack`** to re-share.
   - **Abilities**: Inherit template behavior or customize general/victory/defeat GP, unit EXP, and energy-save percentages, up to 4 ordered `HH:MM` timed windows (inclusive bounds, cannot cross midnight, first match wins), separate **`pilot_exp_percent`** (settled by BattleServer runtime), mission-part permissions, and registered extension JSON payloads (see [pack and extension protocol](operator-pack-protocol.md)).
   - **Drops (`结算掉落`)**: Click **`＋ 添加掉落物品`** to add mutually exclusive rules (0.01% precision, totaling <= 100%, remainder = no drop, uniform integer range).
   - **Delivery & shop handoff**: Choose **`所有玩家免费获得`** (`all_players`, granted on login/operator page; never overwrites a full 100-slot roster) or **`注册为商品`** (`product`), optionally fill **`商城草稿预填`** (name, label, price, `GB`/`MB`, validity), and click **`保存配置草稿`** (Save configuration draft).
4. **Apply server, runtime, client, and shop**:
   - **Ability runtime (only for custom stat combos beyond stock `SkillNo`/`TimeID`)**: **`服务端能力组件`** (Server ability runtime) is only needed when you use custom ability combinations beyond stock `SkillNo`/`TimeID` (such as independent `pilot_exp_percent` or extension payloads); if you only use stock template abilities or custom drops, you can skip this step. When needed, stop target BattleServers, then under **`服务端能力组件`** click **`检查安装`** (Check install) and **`安装配套组件`** (Install runtime).
   - **Apply database**: Click **`应用到服务端`** (Apply to server).
   - **Update client**: Click **`一键写入上方本机客户端（免手动导包）`** (One-click write to local client above, no manual import) above the panel, or click **`生成客户端更新包`** (Generate client update package) to download `SDGO-operator-client.zip` and install on closed clients via **`导入功能扩展包`** (Import Feature Pack) in **`游戏功能`**.
   - **Restart & verify**: Restart affected game services and clients, then click **`读取生效状态`** (Read live status) under **`服务端能力组件`** to confirm BattleServer loaded the startup configuration.
   - **Shop listing (`注册为商品`)**: Click **`前往商城草稿`** (Go to shop drafts) to open **`商城商品`** (`副官商品草稿` card), create the disabled draft, review, save, and **`应用到游戏`**.

Use **`停用自定义配置`** to restore native backups (retaining safe fallback definitions if players already own an added operator). Use **`导出商品登记`** to export `operator-product-registrations.json`.

## Technical details

### Client and server modules

- **Client (`operator_catalog`)**: Hooks native operator GDT loading and inserts records via verified native calls and the native CRT allocator, supporting SPR 10000/11000 and multiframe atlas UVs. Default supply officers enable native `GParts` on client and mission-part permission on server; fixed Chinese names display via the client's codepage-conversion IAT hook without hijacking shop-label hooks or writing Chinese into the `varchar(16)` nickname column. Unregistered entries allocate `1219xxx` category IDs with collision checks.
- **Server (`operator_catalog_server` & SQL adapter)**: Wraps native read/drop procedures with backups, hashes, and conflict checks using its own rule table (not the stock 30s-refresh `tbl_OperatorDropDice`). `gp_percent` maps to `PointAdd`, and `general`/`victory`/`defeat` map to `BattleResult`/`TeamWin`/`TeamLose` (pilot EXP never uses `PointAdd`; unconfirmed fields like `ChangeSp` and `ServiceType` stay inherited; native `SkillNo` 1–27 are protected). Live status requires matching BattleServer PID, module version, catalog revision, profile count, and hook mode. `TraceSettlements` (off by default) logs at most 16 comparisons per process without account IDs or nicknames.

### Pack protocol and extension ABI

See [operator pack and extension protocol](operator-pack-protocol.md) for the complete schema, Manager API (`/api/providers/operators`), and native extension headers [`include/sdgo/operator_effects.h`](../include/sdgo/operator_effects.h) and [`include/sdgo/operator_reward_filter.h`](../include/sdgo/operator_reward_filter.h).

<a id="command-line-tools"></a>

### Command-line tools

Development and offline inspection require Python 3.10+, Pillow, and `pyodbc`:

```powershell
python -B tools/operator_snapshot.py --server-ini "D:\Server\StoreServer.ini" --output "D:\OperatorConfig\source"
```

Omit `--server-ini` for offline mode; pass `--module-binary` for custom `operator_catalog.dll` builds. Use `tools/Initialize-OperatorDefaults.py --workspace <dir> --client <client> --snapshot <snapshot>` to add default supply officers to an existing workspace, and `Install-Operator.ps1 -ClientRoot <game folder>` for unzipped client updates.
