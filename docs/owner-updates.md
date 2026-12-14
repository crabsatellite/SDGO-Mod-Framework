# Owner configuration and content updates

[简体中文](owner-updates.zh-CN.md) · [Back to the feature index](../README.md) · [Manager](mod-manager.md) · [Content and SQL ownership](content-boundaries.md)

Owner profiles let players install the exact framework Mods, shared gameplay parameters, and custom assets selected by a server owner in one step, while keeping personal settings and accounts untouched.

## Programme and owner sources

Players start with a compatible original client and install the official **SDGO Mod Manager**. The framework source supplies Manager, core, Mod DLLs, and generic defaults; the owner content source supplies Mod selection, exact versions, shared parameters, custom units, artwork, and generated catalogs.

The default program source is official GitHub Releases (or a compatible Git SSH/HTTPS mirror). Owner content supports HTTPS manifests/files, Git SSH/HTTPS repositories, offline directories, and ZIP payloads. If an owner also distributes custom client patches (`distribution=owner`), they are published via [owner programme packages](owner-programmes.md) and locked by the same owner profile so players still import only one address.

## Player installation

1. Place **SDGO Mod Manager.exe** from the official release into your compatible client folder and launch it (or click **`添加目录`** (Add folder) in Manager to register that client folder).
2. Open **`更新`** (Updates) in the left sidebar and locate **`玩家联机同步：安装并跟随服主配置`** (Player sync: install and follow owner config).
3. Paste the owner's configuration URL into **`服主配置地址（HTTPS 或 Git 地址，每行一个）`** (for example `https://example.org/training/server-profile.json`) or enter the local path to `server-profile.json` / `profile-source.json` in **`或选择离线 server-profile.json 文件`**.
4. Click **`一键安装／跟随服主配置`** (One-click install / follow owner config). Manager fetches the locked programs and owner content, verifies every digest and dependency, and installs them together.
5. Launch `GOnline.exe` as usual: Manager displays progress, verifies the installation, and opens the game.

Downloads report current file, received bytes, and verified file counts without fixed total-time limits. You can click **`取消本次更新`** (Cancel update) and resume later with **`继续下载并安装`** (Continue download and install); verified files are reused across updates and mirrors. Backup sources must match the exact locked manifest and hashes; failed or incomplete transfers never overwrite the working client.

## Updates before launch

Bound player clients hook into Manager's launch-time check automatically through the framework loader—no separate gameplay Mod, custom launcher, or replacement original executable is required. Unbound clients and directories explicitly set to **`服主 DIY`** keep ordinary startup behavior.

Each time a player opens `GOnline.exe`:

1. Manager checks the owner's remote configuration, downloads any updated programs or content, verifies hashes, and applies the update before opening the game.
2. Stopping periodic background sync (**`管理器运行期间自动同步服主更新（游戏运行中会先等待游戏关闭）`**) does not skip this startup verification.
3. Repeated clicks during an active update share the same pending launch. If an update needs a running game or Manager process to close first, the progress window waits for normal exit rather than terminating the game.
4. If startup warns that an older background Manager is still running for that client folder, exit that old Manager session normally and launch `GOnline.exe` again.

## Owner publication

Server owners prepare and publish updates under **`更新`** (Updates) -> **`服主自制（DIY）与玩家更新包发布`** (Owner DIY & player update publishing):

1. Select your authoring client and switch its mode to **`服主 DIY`** (Owner DIY) via **`切换为服主 DIY`** / **`保存模式`** (Save mode).
2. Review and adopt desired upstream components under **`检查并采用官方框架组件（可选）`** (**`预览官方框架差异`** -> select components -> **`安装所选组件`**), configure shared settings, and generate custom content.
3. Scroll to **`发布服主配置与内容（推荐：日常更新机体、扭蛋、素材与参数）`** (Publish owner config and content) and fill in:
   - **`配置档导出／发布目录（请填客户端之外的文件夹）`**: an output directory outside the client folder (for example `D:\ExampleFeed\training`).
   - **`玩家读取配置档的地址（HTTPS、Git 或本地路径，每行一个）`**: the feed address players will import (such as `https://example.org/training/server-profile.json` or a Git/offline path).
   - **`Git 推送地址（可选；只导出到本地文件夹可留空）`** and **`Git 分支名称`**: optional Git remote and branch (defaults to `content`); leave blank for HTTPS hosting or offline export.
   - **`额外随包分发的客户端相对路径（可选，每行一个，如 sprs/custom）`**: any extra client-relative asset paths beyond registered generator outputs and declared Mod configs.
4. Click **`保存并生成玩家配置档`** (Save and generate player profile).

When no Git remote is set, the output directory (`server-profile.json`, `profile-source.json`, and `content/`) is ready for your HTTPS server or offline transfer. When a Git remote is provided, Manager commits, pushes, and verifies the remote commit using your existing Git credentials or SSH keys. Content edits increment the content revision independently of the locked framework version—you do not need to upgrade programs just to push new artwork or settings.

## Example: deliver fictional training content offline

Assume the author has applied paired definitions/resources for a fictional Training Unit, Training Operator, and Training Pool.

1. In Manager, set the authoring client to **`服主 DIY`** under **`服主自制（DIY）与玩家更新包发布`**, review installed program versions, and confirm the paired client/server content.
2. Under **`发布服主配置与内容（推荐：日常更新机体、扭蛋、素材与参数）`**, set **`配置档导出／发布目录（请填客户端之外的文件夹）`** to `D:\ExampleFeed\training`. Leave **`Git 推送地址（可选；只导出到本地文件夹可留空）`** blank and click **`保存并生成玩家配置档`**. Do not add the whole author workspace, databases, logs, credentials, or private rosters as extra assets.
3. Check the output folder: it contains `server-profile.json`, `profile-source.json`, and `content/`. Confirm generated catalogs, self-authored images, and shared settings are listed; programs remain supplied by the locked Mod source (never put DLLs into `content/` as assets).
4. **Offline delivery:** Copy the entire `D:\ExampleFeed\training` folder (not just a single JSON file) to another PC. On a compatible original client, open **`更新`** -> **`玩家联机同步：安装并跟随服主配置`**, point **`或选择离线 server-profile.json 文件`** to the copied `server-profile.json`, and click **`一键安装／跟随服主配置`**.
5. **Online HTTPS delivery (alternative):** Host the exported folder at `https://example.org/training/` so `https://example.org/training/server-profile.json` serves the manifest and `content/` files, then enter `https://example.org/training/server-profile.json` in **`服主配置地址（HTTPS 或 Git 地址，每行一个）`** and click **`一键安装／跟随服主配置`**.

Editing a self-authored poster and exporting again increments the content revision and file hashes so followers receive the update on their next check or launch.

## State and installation safety

Shared gameplay parameters and custom assets follow owner updates. Personal login, display/FPS settings, and explicitly local preferences remain on the player's PC. Accounts, inventory, currency, passwords, birthday rosters, databases, logs, and recovery data never enter player content, and player installation never runs SQL or database migrations.

All transports share the same staging, SHA-256 verification, journal, and rollback transaction. A failed source, incompatible version, corrupted file, or publisher mismatch keeps the existing installation intact. Content revisions cannot automatically roll backward or reuse the same revision number for different bytes.

## Troubleshooting

- **Missing or rejected update:** Click **`检查服主更新`** (Check owner updates) or check base client compatibility, locked program version, and content revision. For Git feeds, verify your existing SSH key or credential helper; for HTTPS feeds, verify the full manifest and `content/` files are hosted with matching hashes.
- **Game is running / interrupted install:** Close the running game client and retry, or click **`恢复未完成更新`** (Recover incomplete update) if an interrupted transaction left recovery state.
- **Manager needs a restart:** Click **`重启管理器完成自身更新`** (Restart Manager to finish self-update) when prompted after a Manager binary update.
- **Switching servers or returning to solo play:** To switch servers or return to solo play, first click **`解除服主绑定（切回单机／官方默认）`** directly beside your bound directory under **`更新`** -> **`玩家联机同步：安装并跟随服主配置`** (the same button also appears inside **`服主自制（DIY）与玩家更新包发布`**; your personal settings and local files remain intact). After unbinding, you can enter a new owner's configuration URL (or offline manifest path) and click **`一键安装／跟随服主配置`** to join another server.

## Technical details

- **Binding, snapshot limits, and manifest formats:** Client bindings are stored in `sdgo/client-source.json` (`schema_version=3`); content manifests use `server-profile.json` and optional `profile-source.json` descriptors. Server-profile snapshots support up to `16 GiB` of content (`1 GiB` for standalone offline ZIP payloads). Git transfers use the reader's existing credentials/SSH agent without storing tokens or passwords in bindings, and Manager-owned Git commands enable Windows long-path support.
- **Local verification certificates:** Cached downloads and player bindings record local verification certificates (`.verified-bundle.json`, `verified-state.json`, `sdgo-verified-feed.json`, `sdgo-verified-content-ref.json`, `.verified-owner-programme.json`, and `client-runtime-cert.json`) so repeated launches and mirror checks reuse already verified artifacts without re-hashing unchanged trees while rejecting tampered caches.
- **Pre-launch loopback IPC and session receipts:** Startup progress communicates directly with the local Manager over loopback, bypassing system and environment HTTP proxies while preserving proxy settings for remote downloads. Launch handoffs issue single-use, short-lived permits and preserve original quotes and trailing spaces in command-line arguments.
- **Launch diagnostics:** If a launch request is accepted but the game does not open, inspect `sdgo/local-state/launch/<token>.session.json` (connection/submission/polling stages), `<token>.result.json` (update worker outcome), `<token>.server-error.json` (backend init errors), and `.accepted` (request custody only). Manager workspaces redirected via Windows directory junctions are compared by resolved path.
- **Backend identity checks:** `/api/identity` reports `manager_version` and `launch_service_revision` (at least `2` for the current launch lifecycle), while `/api/client-updates` reports consumer thread state, active tasks, queue size, and errors. Progress receipts track `backend_pid` and `backend_url` separately from the UI process and resubmit pending tokens across Manager restarts under the client lease.
