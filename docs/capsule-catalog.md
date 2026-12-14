# Capsule catalog editor

[简体中文](capsule-catalog.zh-CN.md) · [Back to the feature index](../README.md)

![Default capsule templates: edit, save and restore 35 supplementary pools](capsule-editor-demo.webp)

Server owners manage fixed, custom, and activity capsule machines in the **`扭蛋机`** (Capsules) panel of SDGO Mod Manager: create, search, edit, retire, restore, reorder, pick native six-slot templates, adjust prices and weights, manage custom candidates, crop unit portraits, compile client overlays, and apply paired client/server data. Players keep using the original in-game capsule screens and normal launcher.

## Activity reward spacing

The native server picks a starting point and steps through a cycle of 10,000 entries. Weights describe the whole cycle. A short run can still vary. When two neighbouring rewards share a category, the compiler now looks nearby for a valid swap instead of repeatedly moving rewards away from the beginning. Each category and quantity keeps its entry count.

For an existing pool, review the server changes and apply the recompiled sequence. Updating the editor alone leaves the installed sequence in place. Keep the existing machine ID and player progress.

## Built-in fixed-pool defaults

The Mod bundles **35 editable supplementary pools** (machines `79`–`113`, IDs `7901`–`11301`) to cover ordinary A/B/C units and their rare variants.

For a **first-time server installation**, stop the target client and server, open **`扭蛋机`**, expand **`第一步：设置配置文件与游戏／服务器路径`** (Step 1: Set config file & game/server paths), fill in **`配套客户端目录（含 GOnline.exe）`** (Matching client folder, containing `GOnline.exe`) and **`服务器 INI（如 WorldServer.ini；首次安装必填）`** (Server INI, e.g. `WorldServer.ini`; required on first install), leave **`现有扭蛋配置 JSON（首次安装请留空）`** (Existing capsule config JSON; leave blank on first install) blank, and click **`保存位置设置`** (Save locations). Manager validates the 78-pool native baseline, keeps the original 78 pools, adds pools 79–113, and automatically compiles and installs both sides.

- **Default prices**: `1200 × 8`, `1400 × 2`, `1600 × 18`, `7500 × 2`, and `14800 × 5`, each with six positive weights totaling `1000`.
- **Non-destructive updates**: Servers that already have a Mod catalog must point **`现有扭蛋配置 JSON（首次安装请留空）`** to their existing file rather than leaving it blank. Programme upgrades never overwrite owner edits or re-enable retired machines.
- **Restore defaults**: **`恢复默认补齐模板（35 台）`** (Restore default 35 supplementary pools) resets only those 35 pools while preserving native pools, custom capsules, and other author content; compile and apply both sides afterwards.

Publishing a catalog also updates the encyclopedia's activity and custom-capsule acquisition sources across both primary `unit_catalog/catalog.bin` and `unit_catalog/presets/catalog.bin` (showing custom machine numbers such as `2`, and runtime sequential `1..N` ordinary activity machine numbers). Unapplied activity drafts are excluded.

## Step-by-step Manager workflow

1. **Setup locations**: Expand the top **`第一步：设置配置文件与游戏／服务器路径`** / **`工作目录与配置文件路径（点此修改）`** card and fill in your **`现有扭蛋配置 JSON（首次安装请留空）`**, **`配套客户端目录（含 GOnline.exe）`**, **`同步写入的客户端目录（可选；填写后发布时自动同步）`** (Target client folder—**must also be filled in to unlock `导入到游戏`** in Step 4), **`服务器 INI（如 WorldServer.ini；首次安装必填）`**, and optional **`导出／生成目录（可选）`** (Export/output folder).
   *(Developer fields)*: Open **`开发者选项`** (Developer Options) in the bottom-left sidebar to reveal **`概率模板 JSON（可选）`**, **`预览图片目录（可选）`**, **`初始化来源快照目录（可选）`**, **`其他机体图片映射 JSON（可选）`**, **`已构建框架目录（安装用）`**, and **`符号片段（可选）`**. Click **`保存位置设置`**.
2. **Expand the bottom `扩展工作区：独立活动扭蛋机与机体导入素材库` (Extended workspace, when needed)**:
   - **`机体导入素材库`** (Unit Import Assets): Pull descriptions, posters, and assets from unit projects before building activity machines.
   - **`独立活动扭蛋机`** (Dedicated activity capsules): Create, renumber (`1`–`9899`, keeping `9900+` reserved), price, and swap posters (`361×322`) for activity machines.
3. **Edit fixed or custom machines**:
   - Switch between **`固定扭蛋`** (Fixed capsules) and **`自定义扭蛋`** (Custom capsules) tabs, or click **`＋ 新建机台`** (New machine) to copy from a native pattern or existing machine.
   - Edit name, position, price, currency, enabled toggle, six-slot units/weights (totaling `1000`), or custom candidates and 8-slot rules.
   - **Portraits**: Click **`头像 PNG / 取景`** (Portrait PNG & crop) next to an A/B/C unit to upload a PNG (up to 2048×2048, 4 MiB; 32 MiB total), drag/zoom the fixed `163:64` crop box, preview the native card, and save per pose (`姿态 1` / `姿态 2`) or check **`两个姿态使用此 PNG 和取景`** (Use for both poses). Use **`恢复原图`** to revert a pose.
   - Click **`保存配置`** (Save config) in the editor header (this saves only to the catalog JSON, not to the game).
4. **Compile, export, and apply**:
   - **`初始化缺失取得路线`** (Initialize missing acquisition routes): Available when snapshot and client are configured.
   - **`编译客户端更新包`** (Compile client update package): Generates the versioned client files without installing them.
   - **`导出客户端 / 服务端配置`** (Export client/server config): Writes a complete distributable package (`player/` and `server/`).
   - **`导入到游戏`** (Import into game): Close the target client first, then click to write the paired client overlay and server SQL under the same `catalog_revision`. **Restart WorldServer / StoreServer and the client** afterwards so prices and pools refresh.

## Example: a fictional Training Pool and configuration exchange

Prepare six eligible sortie roots with complete resources in your target catalog, and pick a six-slot template matching their grades. Capsule JSON configures pools only—units, weapons, and models must already be registered.

1. In **`扭蛋机`**, click **`＋ 新建机台`** and create a fixed machine named `"训练机池"`. Let the tool allocate its Machine ID and display position.
2. Select the six target units and enter weights `50, 150, 200, 200, 200, 200` (total `1000`). Keep the template's grade layout and set your price.
3. To override an A/B/C portrait, click **`头像 PNG / 取景`**, upload your PNG, adjust the `163:64` crop in the native card preview, and click **`保存头像与取景`**. (PNG bytes and crop data travel inside the catalog JSON—no local file paths are referenced.)
4. Click **`保存配置`**, then **`下载目录 JSON`** (Download catalog JSON). Reimport via **`导入配置`** in the same source workspace while preserving `source_identity`, unit metadata, and `custom_candidate_policy`. (For a different database/source, initialize its own catalog and select units there rather than editing `source_identity`.)
5. Click **`编译客户端更新包`** to check output, then **`导入到游戏`** (with client closed) to apply both sides with matching `catalog_revision`. Distribute the generated `player/` directory to players, and restart servers/clients.

## Player installation

Give players the complete generated `player` directory (including its manifest and `Install-Client.cmd`), or distribute the files through your owner client update. Players close the game and run:

```powershell
.\Install-Client.cmd -GameDir "D:\Games\SDGO" -CheckOnly
.\Install-Client.cmd -GameDir "D:\Games\SDGO"
```

Afterwards, launch the game normally. Note that every pool or portrait change requires matching client files; updating only the framework DLL does not update capsule cards or slots.

## Troubleshooting & rules

- **Fixed vs. custom candidate rules**: New fixed pools use independent weighted selection (6 positive integers totaling `1000`, no consecutive-duplicate suppression or pity counter); unedited native pools keep their native draw sequence. Custom machines keep their 6 base slots and 2 extension slots; adding candidates does not add SR slots. New custom candidates allow SR, SS without a blueprint recipe, or confirmed same-database C/B/A imported roots for ordinary slots under `slot_rules` (ordinary S and recipe-bearing SS are excluded).
- **Reversed display order**: Fixed machines display 8 per page in reverse catalog order. Use the editor's top location badge or the compiler's `placements.json` to find exact in-game page/slot coordinates.
- **Activity machine renumbering, `0099.gdt` order & portrait guard**: New activity drafts continue after existing ordinary activity numbers (`9900+` is reserved for pinned machines such as the collection capsule). Compiled `0099.gdt` rows sort ordinary activity machines ascending by `machine_id` with pinned `>=9900` collection rows kept last; unit portrait compilation also rejects pre-framed `183×107` capsule card sprites and `capsule_spr_lookup` tables as portrait sources to prevent double-darkening. Set a displayed number `1`–`9899` before players draw from the machine; once player draw state exists, renumbering is blocked. At runtime, the activity selector and compiled encyclopedia hints display loaded ordinary activity machines sequentially (`1..N`) without altering SQL `MachineID`s or player draw cursors.
- **Revision mismatch**: Verify the published manifest, client `runtime.ini`, and server `sdgo_mod_CapsuleRuntimeState.CatalogRevision` all show the same `catalog_revision`.

## Technical details

For CLI commands, snapshot initialization, and database tables, see the [authoring and initialization guide](capsule-authoring.zh-CN.md) (Chinese). For Mod integration contracts, overlay GDTs (`0031`, `0033`, `0099`, `0101`, `0154`, `0155`, `uirs/1161.uir`), sprite ID range `60000–65535`, and portrait limits, see [capsule interfaces for other Mods](capsule-integration.md). Native card/position/price-display internals are in [developer notes (Chinese)](capsule-display-fix.zh-CN.md), and weight distribution checks are in [the distribution investigation](investigations/capsule-weighted-distribution.zh-CN.md).
