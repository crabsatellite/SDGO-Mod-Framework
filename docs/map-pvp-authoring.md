# PvP map authoring guide

[中文](map-pvp-authoring.zh-CN.md) · [Map and mission import](map-import.md)

This guide is for authors who build a PvP battle map in Blender or another 3D tool and hand it to a server owner for import. It follows the order of the work: size, coordinates, look, ground, spawns, icon, and packaging, ending with a pre-delivery checklist and common problems. The complete field reference is in [Map and mission import](map-import.md).

The import only reads the map package you provide and generates the records and resources the game needs. The server owner registers it in Manager, compiles it, installs the client package, checks and applies the server rows, and restarts the World/Battle services; players receive the map through the server owner's client package or update.

## Large map publications

New map publications over **128 MiB** of native archives require the [64-bit live resource worker](client-resource-capacity.md). Enable **`64 位资源后台`** (`resource_worker`) in the player profile and distribute the matching Manager and `map_catalog` programmes.

## 1. Decide the size

- **Units**: `1` game unit = `1 cm`. Coordinates and heights in `map.json` use game units.
- **Terrain size**: `terrain.half_extent` is `4096`, `8192`, or `16384` (81.92 m, 163.84 m, or 327.68 m across). Models, spawns, and item points must lie inside it.
- **Play area**: `terrain.play_area` `half_x` and `half_z` are the half widths of the playable area, and `ceiling` is the height limit. Stands and scenery can sit outside it.
- **Reference**: A 160 m stadium uses `half_extent: 8192`, `half_x/half_z: 3050` (~61 m square), and `ceiling: 2000`, suitable for 6v6.

## 2. Coordinates and Blender export

- Game axes: `X` east, `Y` up, `Z` north. Blender axes: `X` east, `Y` north, `Z` up. Exported with default glTF settings (`+Y` up), the compiler converts the axes: **Blender `+Y` is game north**.
- Model in metres. Before export, apply all transforms so scale and rotation are baked into the vertices. In `map.json`, set `"position": [0, 0, 0]` and `"scale": 100` (metres to centimetres).
- `.glb` works, as does `.gltf` with separate `.bin` and texture files. Limits: `64 MiB` per package file, `512 MiB` / `2048` files / `1024` objects per package. Use **glTF Separate** for large models and textures.
- Only static triangle meshes are read (no skins, morph targets, or animations). Each material reads one base colour texture (PNG or JPEG, scaled down above `2048` px) and `baseColorFactor`; translucent materials use `alphaMode: "BLEND"`, optionally with `doubleSided`.
- Give nodes meaningful names (for example `Floor`, `Platform_A`) for `objects[].ground`.
- **Scale**: One model may hold ~1,000,000 vertices and triangles; the compiler splits it into nodes within the client's per-node limits (`65535` vertices, `21845` triangles). The 32-bit client has ~2 GB of memory (enable [4GB Large Address Aware (LAA)](client-resource-capacity.md) for extra headroom on 64-bit Windows); test larger maps before delivery.

## 3. The look: bake lighting into the textures

The client draws only each model's base colour texture—no real-time lighting, normal maps, or specular. Bake shading, shadows, and ambient occlusion into your textures:

1. Give each object a non-overlapping UV map (Smart UV Project is fine). Split large objects into parts with one texture each, aiming at `1–3 cm` per pixel on the ground.
2. Match the sun and sky light to `terrain.lighting` in `map.json`.
3. Bake **Diffuse** (Direct + Indirect + Color) in Cycles using the **Standard** view transform. If shadows are too dark, blend ~10% of a colour-only bake as ambient light.
4. Plug the baked image in as the new base colour texture and remove procedural materials before export.

Watch for:

- **Normals must face outwards.** Turn on **Face Orientation** and verify every visible face is blue (inverted faces bake black).
- **Grass and plants** can be real geometry (a few hundred thousand triangles are fine); matching blade colour to the ground underneath blends best.
- **Camera fading**: Small props fade when blocking the camera; walkable ground and models wider than 30 m stay opaque by default. Override per object with `objects[].camera_fade`, and split stadium walls/pillars into separate objects so only the blocking piece fades.

## 4. Ground and terrain

Units walk on a `257×257` terrain height field (grid spacing = `half_extent × 2 / 256`, ~64 cm at `8192`), not on raw triangles:

- **Terrain only**: Supply `height.png`, terrain layer textures, and masks; the game draws the terrain.
- **Model as ground** (recommended for detailed floors): Set `"ground": ["Floor", "Platform_A"]` on the model object so the compiler samples the top surface of those meshes onto covered terrain vertices, and set `"terrain": {"render": false, ...}` so only the model shows.

Notes:
- **`height.png`**: `257×257` greyscale PNG (8 or 16 bit); black = `min`, white = `max`. **Row 0 is the north edge (Blender `+Y`) and column 0 is the west edge** (same for masks). Verify in Blender by displacing a plane with `height.png`.
- **`ground`**: Select only walkable surfaces (floors, platforms, steps—including raised lawns/stands so units do not sink into them, but never walls or roofs). Detail finer than the grid spacing is ignored.
- **Collision**: `collision: "auto"` generates one box per mesh (good for separate crates/pillars; never use `auto` on an entire stadium—use `"none"` on the stadium and add boxes or separate wall objects), or list 1–64 boxes (`center`, `half_extents`, `rotation_y`).

## 5. Spawns, item points, and launch pads

- `spawns.team_a` and `spawns.team_b` hold 6 points each; `spawns.shared` holds 1–12 points; `grid` mode also requires `grid_respawn_a` and `grid_respawn_b`. Each has `position: [x, y, z]` and `facing: [x, z]` (`[0, 1]` = north).
- Place spawns ~`200` (2 m) above visible ground (minimum `20` above ground, outside colliding objects). Re-seat spawn heights after updating `ground`.
- `item_patterns`: Equal numbers of `red` and `blue` sets (8 points each, max 8 sets, or empty lists `[]`). Points cannot be more than `5` below ground or inside objects.
- `launch_pads`: `position` (trigger center, ~`100` above ground), `target` (landing point inside play area, `>= 20` above ground, below `ceiling`), optional `size` (`50–1000`, default `300`), and `speed` (`16–100`, default `40`). Unobstructed straight flight `157–27081` units. Pads are invisible; place a `collision: "none"` model if you want a visual pad/orb.

## 6. Sky, fog, and music

- `terrain.sky` (`zenith`, `horizon`, `ground`) and `terrain.fog` (`color`, `start`, `end` with `end > start`).
- `terrain.lighting`: `sun_direction` must point downward (`y < 0`) and match your baked textures.
- `presentation.bgm`: An MP3 in the package or `{"native": "BGM\\NNNN.mp3"}`.

## 7. Icon, names, and minimap

- **Names**: `name.zh` and `name.en` (up to 48 chars). `name.en` is rendered in uppercase on the glowing room-icon tag—keep it under ~16 letters/digits/punctuation.
- **Icon (`presentation.preview`)**: Provide a plain **scene picture** (landscape, `>= 480` px wide, no text). The compiler crops it to `120×64` and renders the glowing English name tag above it.
- **Minimap (`presentation.minimap`)**: Square PNG covering the **entire terrain** (`2 × half_extent` across, north up, east right). The compiler crops the battle radar to the play area with an orange-yellow frame.
- `presentation.boundary_lines` (default `true`) paints the play area border on the terrain (hidden if `terrain.render` is `false`).

## 8. `map.json` skeleton

List the SHA-256 of every package file except `map.json` in `files`:

```json
{
  "schema": "sdgo.map-package", "schema_version": 3,
  "map_key": "author.example-stadium",
  "name": {"zh": "示例竞技场", "en": "EXAMPLE STADIUM"},
  "description": {"zh": "两队在圆形竞技场中对战。"},
  "modes": ["normal", "deathmatch"],
  "servers": ["training", "beginner", "expert"],
  "terrain": {
    "half_extent": 8192, "render": false,
    "height": {"image": "terrain/height.png", "min": 0, "max": 0},
    "layers": [{"texture": "terrain/ground.jpg", "tiling": 32}],
    "lighting": {"sun_direction": [-0.4, -1, 0.3], "sun_color": [1, 0.96, 0.88], "bake_shadows": false},
    "fog": {"color": [0.42, 0.52, 0.56], "start": 9000, "end": 16000},
    "sky": {"zenith": [0.12, 0.3, 0.48], "horizon": [0.62, 0.78, 0.82], "ground": [0.35, 0.4, 0.38]},
    "play_area": {"half_x": 3000, "half_z": 3000, "ceiling": 2000}
  },
  "objects": [
    {"model": "models/stadium.gltf", "position": [0, 0, 0], "rotation_y": 0, "scale": 100,
     "collision": "none", "only": "pvp", "ground": ["Floor", "Platform_A"]},
    {"model": "models/walls.glb", "position": [0, 0, 0], "rotation_y": 0, "scale": 100}
  ],
  "spawns": {
    "team_a": [
      {"position": [-2000, 200, -500], "facing": [1, 0]}, {"position": [-2000, 200, -300], "facing": [1, 0]},
      {"position": [-2000, 200, -100], "facing": [1, 0]}, {"position": [-2000, 200, 100], "facing": [1, 0]},
      {"position": [-2000, 200, 300], "facing": [1, 0]}, {"position": [-2000, 200, 500], "facing": [1, 0]}
    ],
    "team_b": [
      {"position": [2000, 200, -500], "facing": [-1, 0]}, {"position": [2000, 200, -300], "facing": [-1, 0]},
      {"position": [2000, 200, -100], "facing": [-1, 0]}, {"position": [2000, 200, 100], "facing": [-1, 0]},
      {"position": [2000, 200, 300], "facing": [-1, 0]}, {"position": [2000, 200, 500], "facing": [-1, 0]}
    ],
    "shared": [{"position": [0, 200, -1500], "facing": [0, 1]}, {"position": [0, 200, 1500], "facing": [0, -1]}]
  },
  "item_patterns": {"red": [], "blue": []},
  "launch_pads": [{"position": [-1650, 300, 0], "target": [-300, 700, 0]}],
  "presentation": {"preview": "images/preview.png", "minimap": "images/minimap.png",
                   "bgm": {"native": "BGM\\0022.mp3"}},
  "files": {"models/stadium.gltf": "<sha256>"}
}
```

## 9. Packaging and delivery

- Folder layout: `map.json`, `models/` (glTF and textures), `terrain/` (height image, layers, masks), `images/` (scene picture, minimap).
- Refresh SHA-256 values in `files` after every edit.
- Hand the folder or archive to the server owner, who registers it under **`地图与任务导入`**, compiles, installs the client package, checks/applies the server plan, and restarts World/Battle services.

## 10. Pre-delivery checklist

- [ ] Blender `+Y` is north; transforms applied; `scale` is `100` in `map.json`.
- [ ] `height.png` and masks have row 0 at the north edge, verified against the model.
- [ ] All visible face normals point outwards (blue in Face Orientation).
- [ ] Lighting and shadows are baked into base colour textures.
- [ ] Every walkable surface is in `ground`; spawns sit ~`200` above the final ground.
- [ ] `team_a` and `team_b` have 6 spawns each; `item_patterns` has matching `red`/`blue` sets of 8 points (or empty).
- [ ] Every file `<= 64 MiB`, whole package `<= 512 MiB`, textures `<= 2048` px.
- [ ] No skins/animations; translucent materials use `BLEND`.
- [ ] Whole stadium does not use `collision: "auto"`.
- [ ] `preview` is a plain scene picture; `minimap` is north-up covering the full terrain.
- [ ] All `files` SHA-256 digests match.

## 11. Common problems

| Symptom | Cause and fix |
| --- | --- |
| Units walk under the floor or rocks poke through | `height.png` is vertically flipped, or a walkable surface is missing from `ground`. |
| Some faces are black in game | Inverted normals during bake. Fix Face Orientation and rebake. |
| Game looks darker/flatter than Blender | Blender viewport used HDRI/world lighting; only baked base colour textures render in game. |
| Whole stadium turns see-through near edges | Split walls/pillars out or set `"camera_fade": false` on the stadium object, and compile with current Manager. |
| High-poly model crashes on load | Compile with current Manager (automatically splits into `65535`-vertex / `21845`-triangle nodes) and check client memory/LAA. |
| Room icon missing English tag | Compile with current Manager (`name.en` is rendered onto the room icon automatically). |
| File exceeds `64 MiB` at registration | Export as glTF Separate or split the model into smaller objects. |
| Spawn reported as "below the ground" | Ground changed after placing spawns; update spawn `y` to ~`200` above the new `ground`. |

For lamps and emissive surfaces, see [Map lighting](map-import.md#map-lighting).
