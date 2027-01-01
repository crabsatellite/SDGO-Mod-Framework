# Map and mission import

[简体中文](map-import.zh-CN.md) · [Back to the feature index](../README.md) · [Large map packages and client LAA](client-resource-capacity.md)

Register custom maps and PvE missions built outside the game with the **map package protocol**: terrain, objects, spawns, sky, minimap, music, phase objectives, enemy waves, character dialogue, cutscenes, and native unit illustration strips. Imported maps appear in the battle room list and imported missions in the mission room list alongside original content.

Building a PvP battle map? Start with the [PvP map authoring guide](map-pvp-authoring.md) (sizing, Blender export, baked lighting, ground, spawns, icon, and checklist). This feature only imports protocol packages—it never unpacks, exports, or modifies the game's original maps and missions.

![Native unit illustration strip](map-native-cutin-demo.webp)

*(Built-in artwork is used here to demonstrate native entrance/exit animation; each owner mission supplies its own artwork.)*

| Component | Role |
| --- | --- |
| **`地图与任务导入`** (Map & mission import) panel | Register map packages, adjust names/modes/servers, compile, install client packages, and apply server rows |
| Client Mod `map_catalog` | Registers imported map/mission rows at startup, streams terrain/model/texture overlays, runs mission cutscenes/events, and enables character dialogue |
| BattleServer Mod `map_catalog_server` | Applies phase pacing and nonlethal boundary feedback; validates mission, phase, participants, and cooldowns |

## Quickstart with built-in `双谷要塞 · 奥德萨作战` (4 steps)

Manager bundles the complete public source of *Twin Valley Fortress · Operation Odessa* (`双谷要塞 · 奥德萨作战`)—an 8-phase mission with four difficulty levels, fortress gate shields, party walking movies, allied retreat, and native unit strips (also in [`examples/maps/twin-valley-fortress`](../examples/maps/twin-valley-fortress); see [`OPEN-ME.md`](../examples/maps/twin-valley-fortress/OPEN-ME.md) and [`CREDITS.md`](../examples/maps/twin-valley-fortress/CREDITS.md)).

![Browsing the OPEN default mission source in Manager](map-open-source-demo.webp)

1. **Setup locations**: Open **`地图与任务导入`** in Manager, expand **`第一步：设置配置文件与游戏／服务器路径`** (Step 1: Set config file & game/server paths) / **`工作目录与配置文件路径（点此修改）`** (Working dir & config file paths — click to edit), set **`地图工作区目录（留空使用 Manager 数据目录）`**, **`配套客户端目录（编译基准与安装目标）`**, and **`WorldServer INI（留空只生成离线发布物）`**, and click **`保存位置设置`**.
2. **Register the default example**: Under **`内置示例地图与任务`** (Built-in example maps & missions), inspect files if desired (browsing never alters a database), then click **`加入示例到工作区`** (Add example to workspace) to copy it into your editable workspace.
3. **Compile & install client package**: Under **`编译与发布`**, click **`编译全部启用的地图`** (Compile all enabled maps). Close the target game client, then click **`安装客户端包`** (Install client package) — or click **`下载客户端包`** to download `SDGO-MapImport-Client.zip` for players.
4. **Apply server rows & restart**: Click **`检查服务端（不写入）`** (Check server) to preview additions/updates and verify zero conflicts, click **`应用到服务端`** (Apply to server) and **`核对服务端数据`** (Verify server data), then **restart WorldServer, BattleServer, and the client**.

## Everyday Manager workflow

- **Register a custom map folder**: Enter the folder containing `map.json` under **`登记地图包`** and click **`登记`** (Register). Re-registering the same `map_key` replaces files while keeping your edited names and settings.
- **Edit per-map settings**: Under **`已登记的地图`**, edit **`中文名称`**, **`英文名称`**, **`发布这张地图`**, **`对战模式`**, **`开放服务器`**, and **`任务`**, then click **`保存`** (or **`上移`** / **`移除`**).
- **Build & deploy controls under `编译与发布`** (all 7 actions):
  - **`编译全部启用的地图`**: Compiles all enabled maps/missions sequentially after original map/mission IDs (reordering/removing maps renumbers subsequent items).
  - **`安装客户端包`**: Installs the compiled client package to the configured client (close client first).
  - **`检查服务端（不写入）`**: Dry-run SQL diff and conflict check (never overwrites non-import rows).
  - **`应用到服务端`**: Commits all map/mission rows in one SQL transaction (and writes immediate-transition mission policy to BattleServers that have `map_catalog_server`).
  - **`核对服务端数据`**: Verifies installed database rows match the compiled publication.
  - **`从磁盘安装地图 ZIP`**: Installs an existing `SDGO-MapImport-Client.zip` directly from disk (supports multi-part >128 MiB archives; close client first).
  - **`下载客户端包`**: Downloads `SDGO-MapImport-Client.zip` for player distribution.

## A minimal example without existing map artwork

Start with a fictional “Training Yard” (flat terrain, one plain-color ground layer, six spawns per team, no models or missions). Requires Pillow in Python, or create the same PNG dimensions in any image editor:

```python
from pathlib import Path
import hashlib
import json
from PIL import Image

root = Path("example-training-yard")
root.mkdir(exist_ok=False)
images = {
    "terrain/height.png": Image.new("L", (257, 257), 0),
    "terrain/ground.png": Image.new("RGB", (64, 64), (90, 120, 80)),
    "images/preview.png": Image.new("RGB", (128, 128), (90, 120, 80)),
    "images/minimap.png": Image.new("RGB", (128, 128), (90, 120, 80)),
}
for name, image in images.items():
    path = root / name
    path.parent.mkdir(parents=True, exist_ok=True)
    image.save(path, format="PNG")

def spawn(x, z):
    return {"position": [x, 100, z], "facing": [0, 1]}

manifest = {
    "schema": "sdgo.map-package", "schema_version": 1,
    "map_key": "example.training-yard",
    "name": {"zh": "训练场", "en": "Training Yard"},
    "modes": ["normal"], "servers": ["beginner"],
    "terrain": {
        "half_extent": 4096,
        "height": {"image": "terrain/height.png", "min": 0, "max": 0},
        "layers": [{"texture": "terrain/ground.png", "tiling": 32}],
        "lighting": {"bake_shadows": False},
    },
    "objects": [],
    "spawns": {
        "team_a": [spawn(-1500, -300 + i * 120) for i in range(6)],
        "team_b": [spawn(1500, -300 + i * 120) for i in range(6)],
        "shared": [spawn(0, 0)],
    },
    "presentation": {
        "preview": "images/preview.png", "minimap": "images/minimap.png",
        "bgm": {"native": "BGM\\0001.mp3"},
    },
    "files": {name: hashlib.sha256((root / name).read_bytes()).hexdigest()
              for name in images},
}
(root / "map.json").write_text(json.dumps(manifest, ensure_ascii=False, indent=2), encoding="utf-8")
```

To add a fictional “30-second drill” mission, save `missions/drill.json` (replace `500` with an NPC template present on both client and server) and add its SHA-256 to `map.json.files` (never list `map.json` itself in `files`):

```json
{
  "schema": "sdgo.map-mission", "schema_version": 1,
  "mission_key": "example.training-yard.drill",
  "name": {"zh": "30 秒演习", "en": "30-second Drill"},
  "description": {"zh": "在训练场坚持 30 秒"},
  "briefing": {"zh": ["坚持 30 秒，熟悉移动和防御。"]},
  "difficulties": [{"level": 1, "required_rank": 1, "time_limit": 120, "lives": 3}],
  "bgm": {"native": "BGM\\0001.mp3"},
  "npcs": {"target": {"template": 500}},
  "phases": [{
    "key": "hold", "objective": {"zh": "坚持 30 秒"},
    "slots": {"ally": 0, "enemy": 1},
    "spawns": [{"npc": "target", "positions": [[600, 100, 0]], "at": 1}],
    "goal": {"survive": 30}
  }]
}
```

Verify `BGM\0001.mp3` exists at the target client (or supply an MP3 in the package). Register, compile, install, and apply again after edits.

## Troubleshooting

- **Missing maps/missions or old labels**: Both client (`map_catalog`) and BattleServer (`map_catalog_server`) must run the same compiled publication; restart WorldServer, BattleServer, and the client after applying.
- **Client logs**: In `sdgo/logs/sdgo.log`, `map_catalog: native map rows registered` and `native mission records registered` confirm startup registration; `imported resource loaded: trns\…` confirms terrain load; `imported mission script call: …` and `imported cutscene finished: …` trace phases and cutscenes. Enable "write the game's native debug log" in Mod settings to list missing record IDs in `app_log`.
- **Washed-out HDR / random loading screen**: Recompile and reinstall with the current Manager; if a mission loading poster shows a random image instead, check `sdgo.log` for `imported mission …: mission poster loading screen` (a gap in mission catalog numbering requires recompiling and reinstalling the workspace).
- **`检查服务端（不写入）` reports conflicts**: The target database already contains non-import rows at those IDs; ensure client and server match the same baseline.
- **Large (>128 MiB) map archives**: Enable **`64 位资源后台`** (`resource_worker`) and install with **`从磁盘安装地图 ZIP`** (see [Client resource capacity](client-resource-capacity.md)).

## Technical details

### Map package protocol (`map.json`)

Every package file (`.glb`/`.gltf`, `.bin`, PNG/JPEG textures, MP3 BGM, `missions/*.json`) must be listed with its lowercase SHA-256 in `files`. Coordinates follow the game world (`X` east, `Y` up, `Z` north, origin at terrain center; `height.png` row 0 = north, col 0 = west; glTF right-handed `-Z` forward converts at compile time; `rotation_y` is clockwise from above with `0` = north, `90` = east). Textures scale down to max `2048` px (opaque stored as JPEG, transparent kept lossless); diffuse colour only (bake ambient occlusion/lighting into base colour textures). Static meshes up to ~1M vertices/triangles split automatically into engine nodes of max `65535` vertices and `21845` triangles. Translucent materials use `alphaMode: "BLEND"` (preserving `baseColorFactor` opacity, PNG alpha, and optional `doubleSided`).

| Field | Meaning |
| --- | --- |
| `schema`, `schema_version` | `sdgo.map-package`, `1`–`4` (named objects require v2; `launch_pads`, `objects[].ground`, and `terrain.render` require v3; `block.ruin` and `block.supports` require v4) |
| `map_key` | Unique identifier: `3..64` lowercase letters, digits, `.`, `_`, `-` |
| `name`, `description` | `{"zh": …, "en": …}`; names up to 48 chars, Chinese description up to 99 UTF-16 code units |
| `modes`, `servers` | PvP modes (`normal`, `deathmatch`, `grid`, `tag`, `captain`, `ai`, `ai_battleship`; empty for mission-only) and servers (`training`, `beginner`, `expert`, `clan`) |
| `terrain` | `half_extent` (`4096`/`8192`/`16384`), `height` (257×257 greyscale PNG, `min`, `max`), `render` (v3, `false` hides terrain mesh), `layers` (1–8 `texture`/`mask`/`tiling`), `lighting` (`sun_direction` `y < 0`, `sun_color`, `ambient`, `bake_shadows`), `fog`, `sky`, `play_area` (`half_x`, `half_z`, `ceiling`) |
| `objects` | Up to 1024 objects: `model` or `native_model`, `position`, `rotation_y`, `scale`, `collision` (`auto`, `none`, or boxes), optional `only` (`pvp`/`mission`); v2 adds `id`, destroyable `block` (`template`, `name`, optional `hp`), `initially_hidden`; v3 adds walkable `ground` (`true` or 1–64 glTF node names sampled onto terrain vertices at spacing `half_extent * 2 / 256`) and `camera_fade`; v4 adds `ruin` and `supports` to `block`, see [Destructible buildings](#destructible-buildings) |
| `spawns`, `sectors`, `item_patterns` | `team_a`/`team_b` (6 each), `shared` (1–12; mission phase `p` respawns at `shared[2p-2]`/`shared[2p-1]`, sector `warp` points, or `enter.area`), `grid_respawn_a`/`b`, named `sectors`, symmetric `red`/`blue` item sets |
| `launch_pads` | v3: up to 64 forced-move volumes (`position` trigger center, `target` landing point inside play area >=20 above ground and below `ceiling`, `size` 50..1000 default 300, `speed` 16..100 default 40, flight length 157..27081 unobstructed) |
| `presentation`, `files` | `preview` (cropped 120×64 under 19-row pixel `name.en` tag), `minimap`, `bgm`, `boundary_lines` (default `true`), and `files` SHA-256 map |

### Mission protocol (`missions/*.json`)

![Native gate states](map-native-gate-demo.webp)

![Native boundary grid and ring](map-native-boundary-demo.webp)

![The party follows native waypoints through the base gate](map-party-walk-demo.webp)

| Field | Meaning |
| --- | --- |
| `schema`, `schema_version` | `sdgo.map-mission`, `1`–`5` (v2: cutins & `transition_delay: "immediate"`; v3: `block_attack` & `enter.blocks`; v4: `section_clear`, `boundary_warning`, `boundary_damage`, `boundary_markings`; v5: `hp_by_difficulty`, `damage_gates`, `retreat_allies`, `party` walking movies) |
| `mission_key`, `name`, `description` | Identifier, name (`name.zh` kept in catalog/room/objective), description |
| `transition_delay` | `native` (default) or `immediate` (skips fixed inter-phase wait while keeping full cutscenes and final settlement) |
| `briefing.zh`, `difficulties`, `bgm` | Up to 5 lines of 49 chars; 1–4 difficulties (`level`, `required_rank`, `time_limit`, `lives`); mission BGM |
| `npcs`, `lines` | `template` or `unit`+`base`, `hp`, `hp_by_difficulty` (v5), `boss`, `name`, `ai`, `label`, `attack`/`special_attack` (0.25–4), `cutin` (`native_sprite` or `image`+`crop` with `line`), `block_attack` (v3, mutually exclusive with `ai`); `lines` (`portrait`, `speaker`, `text`) |
| `banners`, `presentation` | `banners` (512×128 PNG); optional `list_banner` (155×68), `room_icon` (120×83), `room_poster` (250×120), `title` (155×22), `loading` (1024×1024) + `loading_screen` (`poster`/`random`) |
| `area`, `boundary_*` | Starting movable rect `[left x, top z, right x, bottom z]` (needs `opening` cutscene); v4 `boundary_warning` (12s cooldown), `boundary_damage` (nonlethal `permille` 1..999, `cooldown` 0.25..60s), `boundary_markings` (`all`/`initial`) |
| `drops`, `sectors` | Optional end drops (`normal`, `blueprints`, `blueprint_per_mille` 1–50 max 500 total); `sectors` (`warp` 1..8 points, `facing`, `rect`) |
| `cutscenes`, `opening`, `ending` | `length` (1–60s), `actors` (`npc`, `at`, `facing`, `hold`, `side`), `camera` (`pos`/`look`), `events` (`anim`, `move_to`, `banner`, `line`, `effect`, `sound`, `shake`), v5 `party` (`from`/`via`/`to` matching `enter.sector.warp`, `include_wingmen`) |
| `phases` | 1–8 phases: `key`, `objective`, `section_clear` (v4), `goal` (`kill`, `kill_any`, `survive`), `fail` (`time_limit`, `lose`), `spawns` (`at`, `every`, `side`, `min_free`), `slots` (`ally + enemy <= 10`), `enter` (`cutscene`, `lines`, `sector`, `area`, `blocks`, `boundary_warning`), `reward`, `next`, v5 `damage_gates` & `retreat_allies` |

Server plans emit `sdgo.map-import-server-plan/4` (older v1–v3 plans remain readable). GameTest `mission.import_flow` checks movable area containment (`imported mission local area ...` in logs).

## Map environment

Map packages can suggest defaults in `terrain.environment`. Omit it for automatic detection. Insert this fragment in the existing `terrain` object. The client map bundle carries these values and player and owner settings can override them. Panoramas are managed in Manager. A map package cannot refer to a local image path.

```json
{
  "environment": {
    "kind": "outdoor", "sky": "dynamic", "hour": "dusk",
    "weather": "rain", "dynamic": "on", "interval": 150, "chance": 35
  }
}
```

Available values

| Field | Allowed values |
|---|---|
| sky | auto, native, dynamic |
| hour | auto, dawn, day, dusk, night, random |
| weather | auto, clear, cloudy, rain, snow, fog, native, random, dust |
| kind | outdoor, indoor, submerged, space, desert, polar, city |
| shadows | off, low, high |
| dynamic | off, on |
| chance | 0–100% |
| interval | 30–900 s |
| sun | 0–200% |
| ambient | 10–200% |
| clouds | 0–180% |
| height | 40–250% |
| speed | 0–300% |
| reflection | 0–150% |
| waves | 0–200% |
| wet | 0–150% |
| rainVolume | 0–100% |
| windVolume | 0–100% |
| waterVolume | 0–100% |

## Destructible buildings

An object with a `block` has its own HP. The server decides when it is destroyed, and players who join later see it destroyed. With `schema_version` set to `4`, a block may declare two more fields:

- `ruin` is the model left in place afterwards: a packaged `.glb`/`.gltf`, or a client model written as `mdrs\NNNN.mod`. Ruins keep their collision. Without this field nothing remains and the way is open.
- `supports` lists up to three object `id`s that are destroyed together with this one. They can in turn bring down what they support. The links must not form a circle.

Split a tower into sections and let each one name the section it carries. Destroying the base brings the whole tower down. Destroying only the top leaves the rest standing:

```json
[
  {"id": "tower_base", "model": "models/tower-base.glb", "position": [0, 0, 0],
   "block": {"template": 80325, "name": {"zh": "塔楼底座", "en": "Tower base"}, "hp": 9000,
             "ruin": "models/tower-ruin.glb", "supports": ["tower_top"]}},
  {"id": "tower_top", "model": "models/tower-top.glb", "position": [0, 400, 0],
   "block": {"template": 80325, "name": {"zh": "塔楼顶层", "en": "Tower top"}, "hp": 5000}}
]
```

`template` is the number of a destructible object that both the client and the server already have. It sets the hit effect, explosion, sound and camera shake. For players who turn on [collapsing buildings](native-display.md#refined-materials-battle-damage-and-collapsing-buildings), every destructible object breaks apart and falls by itself, so no debris model is needed. Version 2 and 3 packages compile as before.

## Map lighting

![Twin Valley Fortress lamps before and after recompilation](map-lamp-emission.webp)

Existing maps need no edits. Choose each light source by its purpose.

- Place up to seven point lights in `terrain.lighting.lights`, reserving one slot for the sun. Use Y-up world coordinates, RGB intensity in 0–4 with at least one nonzero channel, and a radius of 1–32768 world units. The compiler writes TRN lights and bakes their ground lighting.
- Use glTF material `emissiveFactor` for a glowing surface with RGB values in 0–1. To light the ground below it, add a positive `extras.sdgoLightRadius` of up to 32768 world units. Static meshes bake from their bounding-box centres with instance rotation and scale, up to 256 emitters per map. Destructible objects leave no permanent pool of light. The 16 street lamps in Twin Valley Fortress share one material annotation.
- High-quality lighting adds local spill on nearby units from small stationary emissive meshes. It estimates range from mesh size. Use explicit point lights for a precise radius. Existing fixtures do not need reimporting. The ground bake still uses `sdgoLightRadius`.
- The compilation report includes `point_lights` and `baked_emitters`. Merge this `lights` array into your existing `terrain.lighting` object.

```json
{
  "lights": [
    {"position": [0, 160, 0], "color": [1, 0.65, 0.26], "radius": 800}
  ]
}
```

The importer also bakes emission into the native diffuse texture in linear light. Dark base colours can still emit light. The source texture and its alpha are preserved.
