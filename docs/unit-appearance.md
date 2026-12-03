# Unit appearance

[简体中文](unit-appearance.zh-CN.md) · [Feature index](../README.md)

Customize per-unit **RGB paint** and up to **20 layers of free surface decals** directly inside the game's native Paint and Emblem factory pages. Colors and decal placements are saved per owned unit instance and synced to other players using the companion module.

Thanks to [Bilibili user (UID 6664566)](https://space.bilibili.com/6664566) for inspiring custom unit appearance.

- **Who configures it:** The server owner enables the client and WorldServer components in **SDGO Mod Manager** (and sets decal stock consumption / layer cap). Players customize their units in the in-game factory.

## Setup in SDGO Mod Manager

Both the client and WorldServer modules **default to off** and require the friend-gift carrier (`friend_unit_gift_client` on the client and `friend_unit_gift_server` on Agent/World; gifting itself can stay disabled).

1. **Client (`机体外观 · 客户端`, `unit_appearance_client`):**
   - Enable **`启用机体外观`** (Enable unit appearance, default **off**).
   - Toggle **`启用 RGB 涂装`** (Enable RGB paint) and **`启用自由贴花`** (Enable free surface decals) as desired, then save.
2. **WorldServer (`机体外观 · World 服务端`, `unit_appearance_server`):**
   - Enable **`启用机体外观`** (Enable unit appearance, default **off**).
   - Toggle **`启用 RGB 涂装`** and **`启用自由贴花`** to match.
   - Optionally configure **`新增或换用贴花时消耗纹章库存`** (Consume sticker stock when adding or swapping decals, default on) and **`每台机体的自由贴花上限（层，1–20）`** (Free decal layer cap per unit, `1`–`20`, default `20`).
   - Save settings and **restart both WorldServer and the client**.

Both client and WorldServer must have a feature enabled to edit and save it. Viewers with RGB or free decals disabled see native palette colors or the three native decal slots. Never install legacy `rgb_paint_*` or `surface_decal_*` DLLs alongside `unit_appearance_*`; Manager automatically migrates legacy settings and declares conflicts to prevent duplicate loading.

## RGB paint

![Enter RGB from the native palette, edit and return to native paint](rgb-paint-demo.webp)

1. In the factory, open the native Paint page and click **`RGB 取色`** (RGB color picker) below the right inventory. Wait for server colors to load.
2. Select **`区域 1`** through **`区域 6`** (Region 1..6) on the left, then drag the hue strip, color square, or R/G/B sliders (`0`–`255`), or enter numeric / 6-digit hex values such as `#FF0048` (`Enter` applies, `Esc` cancels).
3. Click **`清洗当前区域`** (Reset current region) to restore that region's original material, or **`还原全部`** (Restore all) to revert to the last confirmed palette.
4. Click **`保存涂装`** (Save paint), review the preview, and click **`确认保存`** (Confirm save). Leaving discards unsaved edits; click **`原生涂装`** (Native paint) to return to the native palette.

- Changing native stock paint invalidates a unit's previous RGB configuration.
- Colors apply in the lobby, waiting room, battle, and transformed forms for that specific unit instance, while native transparency, cloaking, textures, and gloss remain untouched.

## Free surface decals

![Manage twenty layers, preview corner wrapping and restore worn ink in the native page](surface-decals-demo.webp)

1. On the unit's native Emblem page, click **`编辑自由贴花`** (Edit free decals). The panel switches between **`图层`** (Layers), **`属性`** (Properties), and **`纹章库`** (Emblem library) while keeping the 3D preview interactive.
2. Open **`纹章库`**, choose an eligible owned emblem, and left-click the model to place it (up to 20 independent layers, separate from the three native slots; existing free native placements migrate to linked layers).
3. In **`图层`**, drag rows or click **`置顶` / `上移` / `下移` / `置底`** (Top / Up / Down / Bottom) to reorder, toggle individual visibility or native slots, or duplicate/delete draft layers.
4. In **`属性`**, adjust rotation, size, wear, and **`更换划痕`** (Change wear pattern); toggle **`贴合拐角`** (Wrap corners) vs. **`平面投影`** (Flat projection) to wrap across touching fixed armor seams. Right-drag orbits/tilts the camera, or switch to **`调整视角`** (Orbit view) to use left-drag rotation.
5. Click **`核对并保存`** (Review & save) to inspect required emblem stock and counts, then click **`确认保存`** (Confirm save) (or **`返回编辑`** to continue editing at no cost).

- **Stock & wear rules:** By default, adding, duplicating, or swapping a decal consumes one item per new layer; moving, resizing, rotating, reordering, hiding, and editing wear are free (returning wear to `0%` restores clean ink). When consumption is disabled, players must still own, have equipped, or have unlocked that emblem. Lowering **`每台机体的自由贴花上限（层，1–20）`** preserves existing layers above the cap while blocking further additions.
- **Custom emblems:** Server owners can add custom decal images via [Custom sticker import](sticker-import.md); matching client content delivers the artwork to all viewers.

## Troubleshooting and AI handoff

| Symptom | What to check |
| --- | --- |
| No **`RGB 取色`** or **`编辑自由贴花`** button | Confirm **`启用机体外观`** and the sub-switch are enabled on **both** Client and WorldServer, `friend_unit_gift_*` dependencies are installed, and both sides restarted. |
| Left-click does not place a decal | Wait until the 3D model finishes loading, click directly on the armor surface (not outside the viewport), and make sure you are not in **`调整视角`** mode. |
| Layer action buttons disabled | An empty layer list intentionally disables Duplicate, Delete, Ordering, and Save while keeping **`属性`**, **`纹章库`**, Add, and Cancel active. If all controls freeze, update the client Mod and restart. |
| Stuck on match loading | Inspect the room's BattleServer and [multiplayer loading synchronization](loading-sync-fix.md). |

When reporting issues via Manager's **Copy for AI**, include client/World Mod versions, affected page, reproduction steps, whether both sub-features are enabled, and anonymized screenshots (no credentials or databases).

## Technical details

- **Exit cleanup safety:** Decal-texture and wear-mask destructors query Windows `RtlDllShutdownInProgress` (resolved at module init) to skip native D3D `Release` during process termination after driver threads stop, while preserving normal cache eviction and unload cleanup.
- **Architecture & consolidation:** `unit_appearance_client` separates RGB material and decal projection hooks internally; `unit_appearance_server` registers one authenticated extension range (`friend_unit_gift` carrier) and dispatches commands by active switches, keeping `dbo.sdgo_mod_rgb_paint`, legacy `dbo.sdgo_mod_surface_decal`, and independent layer/unlock/idempotent receipt tables compatible. Manager's `consolidates` contract migrates legacy `rgb_paint_*` / `surface_decal_*` flags and enforces conflicts.
- **RGB input & cutscene hooks:** RGB mode intercepts the verified virtual update slot to block covered inventory drags while forwarding OC observers. Cutscene RGB observation attaches at the complete join of the alternate-model branch without spanning interior branch targets.
- **Independent decal wire protocol (`0x1022`–`0x1025`):** Commands `0x1022` GET, `0x1023` QUOTE, `0x1024` COMMIT, and `0x1025` paged owned catalogue (`include/sdgo/layered_decal.h`, `layered_decal_wire.h`). Schema v3 uses a 40-byte header plus 72 bytes per layer (`1480` bytes for 20 layers; max `1768` bytes for a full quote) inside the unchanged fixed carrier. Quotes canonicalize float values and bind actor, unit, revision, draft, and policy to an idempotent short-lived token.
- **Cross-part seam math & rendering:** Fixed armor groups are derived from native parent links, full animation clip bindings, and local tracks (never a single equal pose), keeping bones/moving joints separate and projecting derived vertices in each part's local space with per-draw drift bounds. Battle visibility checks covered material groups, honors native opacity/cloaking/cubemap reflection, and never indexes beyond the three native decal material slots.
