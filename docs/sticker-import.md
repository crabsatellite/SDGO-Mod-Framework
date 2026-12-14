# Custom sticker import

[简体中文](sticker-import.zh-CN.md) · [Back to the feature index](../README.md)

![Native library, placement preview, server-confirmed save and a fresh entry](sticker-import-demo.webp)

Open **SDGO Mod Manager → 服主工具 → 自定义贴纸导入** (Custom sticker import; panel title **`自定义贴纸`**) to turn an image into an in-game emblem. Each project stores a name, a transparent PNG, and a first-placement size, and outputs paired client resources and server definitions while keeping original emblems intact.

Baseline Chinese sticker names come from the [separate sticker localization Mod](sticker-localization.md); authored sticker names stay under your own control.

## Quickstart with the built-in preset (5 steps)

Use the built-in **`大肥鱼`** preset to verify your pipeline end-to-end before creating custom artwork:

1. **Create & save the project**: Under **`贴纸项目`**, click **`使用此预设`** (Use this preset) on the **`大肥鱼`** card. Under **`项目信息`**, select your **`客户端`** (Client) and **`服务器`** (Server), check **`首次放置尺寸`** (`0.2–8.0`), and click **`保存项目`** (Save project).
2. **Run pre-install check**: Under **`安装到游戏与生成玩家包`** (Install to game & generate player package), click **`1. 安装前检查（可选）`** (Pre-install check, optional) to verify the client build, ID allocation, resources, and server ownership.
3. **Install to the client**: Close the target game client, then click **`2. 安装到本机客户端`** (Install to local client) (or click **`生成玩家分发包`** (Generate player package) to download a compiled ZIP for distribution).
4. **Apply to the server**: Stop your server group, click **`预览数据库 SQL（可选）`** (Preview database SQL, optional) if you want to inspect it first, then click **`3. 写入服务端数据库`** (Write to server database) and confirm the change dialog.
5. **Restart & use in game**: Restart the server and client normally. Grant the emblem using your existing inventory, shop, or reward tools, then place, preview, and save it in the factory sticker library. (Consumption rules follow [unit appearance](unit-appearance.md).)

Import registers definitions only—it never grants inventory, creates shop offers, or sets prices. Players receive the matching client files through **the server owner's client package or update** without running database scripts.

## Importing custom artwork

Click **`新建空白项目`** (New blank project), fill in **`名称`**, **`说明`**, **`客户端`**, and **`服务器`**, then select an image under **`图片`** (`<= 16 MiB`) and click **`导入所选图片`** (Import selected image):

- **Supported formats**: The **`图片格式`** card lists all codecs enabled on your machine (typically PNG, JPEG, BMP, GIF, WebP, TIFF, TGA, DDS, ICO, AVIF, HEIC/HEIF, and a bounded shape-only SVG subset). Animated GIF/WebP inputs require checking **`如果 GIF / WebP 是动画，确认只使用第 1 帧`** (Keep frame 1 only).
- **Transparency & sizing**: Existing alpha transparency is preserved (white backgrounds are not auto-removed). Textures normalize to a `512 × 512` aspect-preserving canvas with transparent padding.
- **Preview vs. in-game size**: **`制作预览尺寸`** controls the **`灰底盾牌参考框与透明棋盘格预览`** (Gray shield reference frame & transparent checkerboard preview) stage in Manager; **`首次放置尺寸`** (`0.2–8.0`) controls the initial free-layer size when placed on a unit in the factory (players can resize afterwards).

## Troubleshooting

- **Missing client/server operations**: If buttons under **`安装到游戏与生成玩家包`** are disabled, check the status banner in that card for the exact missing host selection or unsaved project state (always click **`保存项目`** before running native actions).
- **Deleting or reopening a project**: **`删除项目`** removes only the Manager project; already-installed server definitions and player inventory remain intact. Click **`重新打开`** (Reopen) on a saved project to reload or adjust it; reapplying an installed project preserves its native ID.
- **Developer diagnostics**: Open **`开发者选项`** (Developer Options) in the bottom-left sidebar to expand **`开发者详情`** JSON receipts inside **`安装到游戏与生成玩家包`**.

## Technical details

### Neutral image-package protocol (`sdgo.owner-stickers/1`)

```python
from pathlib import Path
from owner.stickers import images, protocol

canonical = images.canonicalize_raster(
    Path("roundel.png").read_bytes(), source_name="roundel.png"
)
entry = protocol.make_sticker(
    "training-roundel", "Training roundel", canonical,
    settings={"default_width": 2.0, "default_height": 2.0},
)
manifest = protocol.make_manifest([entry])
protocol.validate_payloads(
    manifest, {entry["image"]["path"]: canonical["png"]}
)
Path("manifest.json").write_bytes(protocol.encode_manifest(manifest))
```

Each asset uses `images/<id>.png` with declared byte count, dimensions, and SHA-256 (authoring input only, never copied directly into the game). Manager's `sdgo.sticker-project/1` adds a 32-character hex project ID and selected hosts; `owner.stickers.compiler.definition(project, image, native_id)` validates a native definition (names up to 49 BMP characters).

### Native contract (`SDGOST1`)

| Output | Purpose |
| --- | --- |
| `catalog.bin` | `SDGOST1` v1 catalog: kind-38 409-byte emblems, linked kind-34 614-byte categories, and separate first-placement dimensions |
| `definitions.json` | Project ownership, emblem/category IDs, names, source-image hashes, and default sizes |
| `resources.zdx` / `resources.zpk` | Validated thumbnail and material resources |
| `resource-overlay.ini` | SHA-256 binding for the sealed resource archive |
| `manifest.json` | Portable content hashes used by owner-profile distribution |
| `server-plan.json` | Definition-only plan, without credentials or player grants |

- **Linked category & offsets**: Original inventory/grant procedures require the linked family-17 category (`RefIndex` pointing to the emblem). The ordinary-emblem layout uses unrestricted level/faction/unit fields and `StickerType=1`, with native name at `+5`, SPR path at `+109`, material path at `+209`, and `+205` kept zero (`default_width`/`default_height` live in the catalog extension).
- **Resource broker & SQL**: Only `sprs/sdgo_stickers_<id>.spr` and `txrs/sdgo_stickers_<id>.txr` are served by the `sticker_catalog` domain without rewriting original archives. Server application checks ownership and commits fixed definitions and hashes in one transaction (using an ASCII internal token in SQL while displaying the client UTF-16 name). Client installation uses a cross-process target lease, hash receipts, and a durable recovery journal.
