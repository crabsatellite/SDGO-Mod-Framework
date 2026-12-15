# Unified Mod Manager

[简体中文](mod-manager.zh-CN.md) · [Back to the feature index](../README.md)

![Check, download and install programme updates](manager-updates-demo.webp)

SDGO Mod Manager is the single local interface for installing framework Mods, toggling features, configuring parameters, managing server owner tools, and syncing owner updates. Users do not need to install Python or open separate per-feature utilities, and the game continues to launch through `GOnline.exe` as usual.

## Quick start

1. **Open Manager:** Launch **0_更新与管理** at the top of the client folder, or run **SDGO Mod Manager.exe** from the framework package. (The first normal launch creates **0_更新与管理**; **`生成客户端内快捷方式`** (Create Client Shortcut) restores it if missing, without creating a desktop shortcut.)
2. **Add folders:** Click **`添加目录`** (Add folder) to select your client folder (containing `GOnline.exe`) and any server folders you host (`BattleServer`, `AgentServer`, `WorldServer`). Manager automatically installs the framework and lists available features.
3. **Follow an owner or configure features:**
   - **Players following a server owner:** Open **`更新`** (Updates) -> **`玩家联机同步：安装并跟随服主配置`** (Player sync: install and follow owner config), enter the owner's configuration URL or offline manifest path, and click **`一键安装／跟随服主配置`** (One-click install / follow owner config). Then launch `GOnline.exe` normally.
   - **Standalone players / owners:** Open **`游戏功能`** (Game features), toggle Mods on or off, or click **`设置`** (Settings) -> **`保存设置`** (Save settings).
4. **Restart to apply:** Restart the corresponding game client or server for saved changes to take effect.

## Everyday management

Use **`当前目录`** (Current Directory) at the top to switch between added client and server folders. **`添加目录`** (Add folder) and **`浏览…`** (Browse) in settings open the Windows folder or file picker (falling back to a text box if the picker cannot open).

Under **`游戏功能`** (Game features), each card shows its name, a short description, and a switch. Configurable Mods show **`设置`** (Settings); others show **`说明`** (Details). Use **`分类总开关（排查问题用）`** (Category master switches, for troubleshooting) at the bottom to toggle an entire category (`gameplay` or `network`) at once.

For client folders, **`导入功能扩展包`** (Import Feature Pack) installs generated runtime ZIP packages (such as unit or operator client packages). Note that the player FRP zip (`SDGO-player-connection.zip`) contains only `config.ini` (no `mod.ini`), so extract it directly into the client game root folder and enable **`客户端网络映射（FRP 联机）`** (Client network routing) under **`游戏功能`** (or follow **`玩家联机同步：安装并跟随服主配置`**), rather than using **`导入功能扩展包`**.

When only client folders are added, the sidebar shows **`游戏功能`** (Game features), **`内置修复`** (Built-in Fixes), and **`机体图鉴`** (Unit Encyclopedia; see [unit encyclopedia](encyclopedia.md)). Adding a server folder—or clicking **`我是服主：显示服主工具`** (I am a server owner: show owner tools), which can be collapsed with **`收起`** (Collapse)—reveals the 19 **`服主工具`** (Owner tools) panels and **`后台任务`** (Background tasks):

- **`战斗奖励`** (Battle rewards)
- **`副官与能力`** (Operators and abilities)
- **`扭蛋机`** (Capsule machines)
- **`商城商品`** (Shop catalog)
- **`FRP 配置与分发`** (FRP configuration and distribution)
- **`AI 机体清单`** (AI unit catalog)
- **`任务行为`** (Mission behavior)
- **`原版任务生命次数`** (Original mission life limits; see [mission lives](mission-lives.md))
- **`收藏扭蛋`** (Collection capsule)
- **`机库整理与批量回收服务端`** (Hangar sort, exchange & blueprint cleanup server)
- **`机体导入`** (Unit import)
- **`节日与生日赠礼`** (Holiday and birthday gifts)
- **`公告与展示规则`** (Announcements and display rules)
- **`登录页面机体展示`** (Login screen unit showcase)
- **`AI 机师互动台词`** (AI pilot dialogue)
- **`地图与任务导入`** (Map and mission import)
- **`新手保护`** (Newcomer protection)
- **`自定义贴纸`** (Custom stickers)
- **`机师装备管理`** (Pilot equipment management; see [reusable pilot equipment](pilot-equipment.md))
- **`后台任务`** (Background tasks)

Identify custom content files with the [import route table](content-boundaries.md#choose-the-correct-custom-import-route) by checking the root manifest rather than just the `.zip` extension.

How saving works is shown on every page:

- **Feature card switches** save immediately when clicked and take effect after restarting the game or server.
- **Settings and manual-save pages** keep a save bar at the bottom listing unsaved edits with **`保存设置`** (Save settings) and **`放弃修改`** (Discard changes). Each field is tagged **`即时生效`** (Immediate) or **`重启后生效`** (After restart). Leaving with unsaved changes prompts first.
- **Tool-specific save controls:** **`节日与生日赠礼`** saves common rules and the server's private roster separately (with **`保存全部并重启后台任务`** to save both and restart the background task). **`战斗奖励`** saves each section independently, **`FRP 配置与分发`** uses **`保存配置`** and **`导出玩家配置包（先保存）`**, **`收藏扭蛋`** uses numbered steps, and **`扭蛋机`** keeps its list and editor scrolling independently.
- **Status feedback:** Save results float at the bottom right (errors stay visible until closed). Long pages show a section index bar under the title and a back-to-top button.

## What the game loads

- Every entry under **`游戏功能`** (Game features) and **`内置修复`** (Built-in Fixes) is a runtime Mod. A client or server loads only enabled Mods; disabled Mods log `disabled by configuration`.
- **`服主工具`** (Owner tools) panels run only inside Manager; the game never loads them, and runtime Mods read the data they export.
- Some runtime Mods stay off until enabled by an owner's publication (for example, `unit_catalog` and `unit_catalog_server`).
- Developer diagnostics start off and appear only after enabling **`开发者选项`** (Developer Options); normal updates and owner profiles never install them.

## Dependencies, data and activation

Manager checks required and optional dependencies, interface versions, conflicts, and loading cycles before toggles, category switches, setting saves, and package installs. Installed unit, operator, and capsule content protects its required runtime from accidental removal.

Upgrading Manager or the framework does not migrate SQL databases, reset switches, or delete existing content. Explicit actions that modify core server data (units, capsules, operators, stickers, etc.) display their data impact before confirmation and require the selected native service group to stop (Manager never terminates game servers for you). **`服务端数据变更生效状态`** (Server data activation status) displays saved settings, committed data, and verified runtime activation separately.

## Updates

### Owner profiles and content

Players prepare a compatible original client, enter an owner configuration URL or local manifest path under **`更新`** (Updates) -> **`玩家联机同步：安装并跟随服主配置`** (Player sync: install and follow owner config), and click **`一键安装／跟随服主配置`** (One-click install / follow owner config). When launching `GOnline.exe`, Manager synchronizes the locked official baseline, optional owner patches, and content in one verified transaction; see [owner configuration and content updates](owner-updates.md) and [owner programme packages](owner-programmes.md).

Owners check upstream updates, export their profile and `content/` from their authoring client, and distribute via HTTPS, Git, or offline directories. See [content ownership](content-boundaries.md).

### Manager and official framework updates (`管理器与官方模组框架更新`)

Open **`更新`** (Updates) in the sidebar to choose an update channel:

- **`正式版 Stable（推荐）`** (Official Stable, recommended): installs only published Stable features.
- **`测试版 Beta（含开发中的新功能）`** (Beta, includes features in development): installs both Stable and Beta features.

Neither channel installs developer diagnostics. Automatic update checks run at startup and hourly while Manager is open, or manually via **`检查更新`** (Check for updates) and **`立即更新`** (Update now). Manager persists local verification certificates (`.verified-bundle.json`, `verified-state.json`, and `client-runtime-cert.json`) binding each verified remote commit/digest to local file sizes and modification timestamps so already-current checks skip redundant downloads, archive extraction, and full payload re-hashing while immediately re-verifying if any file changes on disk. When Manager itself updates, click **`重启管理器完成更新`** (Restart Manager to finish update). Running games and servers are never force-closed; updates wait until they exit.

Each added directory has a maintenance mode: **`单机／官方默认`** (Solo / Official default), **`服主 DIY`** (Owner DIY), or **`联机玩家`** (Online player). Upstream updates preserve switches, settings, declared config files, custom Mods, and local data. Under **`界面时区设置（默认跟随系统时间，一般无需修改）`** (Interface timezone settings; follows system time by default), display timezones default to server-local time or can be overridden via a UTC offset in minutes on the **`更新`** page without changing Windows system time.

## Built-in Fixes and Developer Options

Automatic fixes (IME fixes, startup crash fixes, relay log fix, rank progression fix, and similar repairs) appear under **`内置修复`** (Built-in Fixes) and work automatically without configuration. New-account defaults stay in **`游戏功能`** (Game features) for convenient owner access.

Open **`开发者选项`** (Developer Options) at the bottom left to view internal Mod IDs, versions, raw INI keys, diagnostics, and temporary toggles for automatic fixes. Everyday server management and content authoring do not require developer mode.

## AI handoff

Every feature details page and owner tool panel includes **`遇到问题？`** (Having trouble?) with two buttons: **`复制给 AI 配置 / 排查`** (Copy for AI setup / troubleshooting) and **`发现 Bug，复制报告`** (Found a bug, copy report). You can paste the copied text into DeepSeek or another AI:

- Setup / troubleshooting bundles the feature's purpose, config paths, registered values, and status without reading or copying passwords or tokens.
- Bug report points to the [GitHub repository](https://github.com/crabsatellite/SDGO-Mod-Framework), instructs the AI to check for duplicate issues first, and never embeds local absolute paths or private endpoints.
- Do not paste credentials, real accounts, private snapshots, or original game assets into public issues. See [contribution rules](contributing.zh-CN.md) and [registration design](mod-manager-design.zh-CN.md).

## Technical details

### Registration, services and UI library

- Each Mod's `manager.json` declares standard/developer fields, storage targets (`config.ini` / `mod.ini`), value bounds, and activation modes (`hot_reload` vs `restart_required`).
- Dynamic owner tools register as standard Providers behind Manager's session token, `ConfigurationRevision` / `ConfigurationApplied` receipts, cross-process locks, and atomic writes.
- Long-running background workers register via `workspace.services.register`, and internal IPC channels share the same registry. Core server catalog updates verify native process startup, listeners, and table loading completion.
- The UI uses SDGO Mecha UI (`manager/static/ui.css`, `ui.js`; gallery at `/ui-kit.html` in developer mode). Unit and hangar art is read at runtime from the selected client's `GPackData`; no game artwork is bundled.

### Building Manager and releases

```powershell
python -m pip install -r manager/requirements-build.txt
powershell -ExecutionPolicy Bypass -File tools/build_mod_manager.ps1
```

Run `python tools/mod_manager.py` to launch from source. Publishers build releases with `python tools/build_release.py --build --channel stable --version X.Y.Z` or `--channel beta --version X.Y.Z-beta.N`. Pushes to `master` create Beta releases; stable version tags create Stable releases.

### Local-only Mods and distribution guards

Local-only Mods install under `sdgo/local-mods/<id>/` (case-insensitive) and are ignored by version control and rejected by all public export/packaging paths. A local-only Mod declares `distribution=local_only` in `mod.ini`, `"distribution": "local_only"` in `manager.json`, `{"distribution":"local_only","redistributable":false}` in repository `distribution.json`, and carries the framework's non-redistributable source/binary markers.

Every public Mod bundled in this repository declares `public` in both manifests. `tools/distribution_guard.py` enforces fail-closed checks across Git index, commits, ranges, source trees, staged directories, and ZIP archives (with `--allow-legacy-public` only for legacy dual-undeclared public manifests):

```powershell
python tools/distribution_guard.py --git-index
python tools/distribution_guard.py --git-tree HEAD
python tools/distribution_guard.py --git-range origin/master..HEAD
python tools/distribution_guard.py --source-path .
python tools/distribution_guard.py --path build\public-package
python tools/distribution_guard.py --archive dist\SDGO-ModFramework-X.Y.Z.zip
```
