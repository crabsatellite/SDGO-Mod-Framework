# Owner programme packages

[简体中文](owner-programmes.zh-CN.md) · [Manager](mod-manager.md) · [Content boundaries](content-boundaries.md)

**Who needs this:** Only server owners who build and distribute their own custom client Mods (`distribution=owner` DLLs) from a private development repository. If you only distribute custom units, operators, maps, capsules, shop offers, stickers, or shared INI settings, you do not need an owner programme package—use [owner configuration and content updates](owner-updates.md) directly.

An owner programme package locks an official framework baseline together with explicitly distributable client patches. Units, audiovisual assets, and shared settings remain in the separate content layer, while players still import only one owner configuration address and launch `GOnline.exe` normally.

## Publish from Manager

1. **Select a baseline:** Open your authoring/maintainer client in Manager, go to **`更新`** (Updates) -> **`整合包维护与服主发布`** (Pack maintenance and owner publication), switch to **`服主 DIY`**, and adopt the official framework baseline you tested.
2. **Install owner Mods:** Install your separately built owner Mods (`distribution=owner`) under `sdgo/owner-mods/<id>/`.
3. **Publish programmes:** Scroll to **`发布本服程序`** (Publish owner programmes) and fill in:
   - **`本服程序发布目录`** (Owner programme publish directory): an output directory for the programme package.
   - **`本服程序镜像地址（每行一项）`** (Owner programme mirror URLs, one per line): player-accessible HTTPS, Git, or offline locations serving the same release.
   - **`本服程序 Git 发布地址（可选）`** (Owner programme Git publish URL, optional) and **`本服程序分支`** (Owner programme branch, for example `owner-runtime/beta`).
   - Select the Mods to include and choose **`本服测试版`** (Owner beta) or **`本服正式版`** (Owner stable).
4. Click **`保存并发布本服程序`** (Save and publish owner programme).
5. **Lock with content:** Under **`发布服主配置与内容`** (Publish owner config and content), click **`保存并导出服主配置档`** (Save and export owner profile) so the owner profile locks both this programme revision and your content. Advancing a programme branch alone does not bypass an earlier revision lock in the player's profile.

### Example: fictional `training_hud` patch

Suppose an owner builds a fictional client HUD patch `training_hud` marked `distribution=owner` and installs it to `sdgo/owner-mods/training_hud/` on the authoring client:

1. Under **`发布本服程序`**, set **`本服程序发布目录`** to `D:\ExampleFeed\training-programmes`, check `training_hud`, select **`本服测试版`**, and click **`保存并发布本服程序`**.
2. Under **`发布服主配置与内容`**, export the profile to `D:\ExampleFeed\training`. The exported `server-profile.json` locks both the official baseline and the `training_hud` programme revision; players import only the single profile address under **`服主配置与内容更新`**.

## Distribution scopes

| Scope | Install directory | Distribution route |
| --- | --- | --- |
| `public` | `sdgo/mods/` | Official or fork framework Release |
| `owner` | `sdgo/owner-mods/` | Explicit owner programme package |
| `local_only` | `sdgo/local-mods/` | Local machine only (never exported) |

The owner's **`本服正式版`** / **`本服测试版`** channel is independent of the official Stable/Beta channel. A formal owner combination may lock a tested official Beta baseline when required by its Mods, and both programme and content mirrors must match the chosen owner channel.

## Troubleshooting

- **Incompatible baseline rejected:** Select an official baseline that supports the owner-programme capability.
- **Identity, channel, revision, or digest mismatch:** Fix the hosted release or matching mirror rather than swapping in another package.
- **Rolling back a programme:** Publish a new configuration revision locking the previously accepted programme revision; reusing a revision number for different bytes or lowering a revision number automatically is rejected.
- **Git access scope:** Source repositories and player distribution endpoints have different audiences—never put server secrets on another branch of a private Git repository readable by players.

## Technical details

- **Manifest & lock contracts:** `owner-programme.json` uses kind `sdgo-owner-programme`, schema `1`, recording publisher identity, channel, revision, official baseline lock, selected Mod versions, and each file's byte size and SHA-256. Git bindings pin a commit; HTTPS and offline feeds preserve immutable revision directories.
- **Owner profile schema 2 & Manager self-update:** Owner profiles using an owner programme layer use `schema_version=2` (rejected by older Managers rather than silently ignoring patches) and `manager_policy=owner`, allowing the matching Manager executable to update alongside the programme and hand off pending launches across self-replacement via persistent completion receipts.
- **Mod manifests & binary markers:** Both `mod.ini` and `manager.json` must declare `distribution=owner`, and the compiled DLL must carry the framework's owner-distribution marker. Programme packages accept only the module DLL, both manifests, and an optional symbol fragment—never original game files, server DLLs, SQL, credentials, or assets.
- **Quarantine in managed player clients:** Undeclared files inside managed Mod root directories (`sdgo/mods/`, `sdgo/owner-mods/`) are moved to local recovery storage and removed from the loading path while ordinary personal files are preserved. Maintainer DIY directories are not automatically quarantined.
