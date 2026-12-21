# 对战地图制作指南

[English](map-pvp-authoring.md) · [地图与任务导入](map-import.zh-CN.md)

这份指南写给在 Blender 等 3D 软件里制作对战（PvP）地图、再交给服主导入的作者。按制作顺序说明尺寸、坐标、画面、地面、出生点、图标和打包，最后附交付前检查清单与常见问题。完整字段定义见[地图与任务导入](map-import.zh-CN.md)。

导入只读取你提供的地图包并生成游戏需要的记录与资源；服主在 Manager 中登记、编译、安装客户端包并写入服务端，玩家通过服主提供的客户端包或更新获得地图。

## 大体积地图发布

新版地图发布包的原生归档总量超过 **128 MiB** 时，玩家配置档必须启用[游戏运行时的 64 位资源后台](client-resource-capacity.zh-CN.md)，并提供配套的 Manager 与地图导入 Mod。

## 1. 先定尺寸

- **单位**：`1` 游戏单位 = `1` 厘米。`map.json` 中的坐标、高度均用游戏单位。
- **地形大小**：`terrain.half_extent` 只能取 `4096`、`8192` 或 `16384`（对应边长 `81.92`、`163.84`、`327.68` 米），模型、出生点、道具点必须落在地形范围内。
- **活动范围**：`terrain.play_area` 的 `half_x`、`half_z` 为可活动区域半宽，`ceiling` 为高度上限；看台与远景装饰可放在范围外。
- **参考**：160 米直径场馆可使用 `half_extent: 8192`、`half_x/half_z: 3050`（约 61 米见方）、`ceiling: 2000`，适合 6v6 对战。

## 2. 坐标与 Blender 导出

- 游戏坐标：`X` 向东、`Y` 向上、`Z` 向北；Blender 坐标：`X` 向东、`Y` 向北、`Z` 向上。用默认 glTF 设置（`+Y` 向上）导出后编译器自动换算：**Blender 的 `+Y` 就是游戏的北**。
- 在 Blender 按米建模；导出前对全部物件执行「应用全部变换」，并在 `map.json` 设置 `"position": [0, 0, 0]`、`"scale": 100`（米换算厘米）。
- 支持 `.glb` 或 `.gltf`（附独立 `.bin` 与贴图）。包内单文件不超过 `64 MiB`，整包不超过 `512 MiB`、最多 `2048` 个文件、最多 `1024` 个物件；大模型建议用「glTF 分离」导出。
- 仅支持静态三角网格（不支持骨骼、形变和动画）；每个材质读取一张基础色贴图（PNG/JPEG，超过 `2048` 像素自动缩小）与 `baseColorFactor`，半透明材质使用 `alphaMode: "BLEND"`（可配 `doubleSided`）。
- 节点起有意义的名称（如 `Floor`、`Platform_A`），便于后续在 `ground` 指定可行走表面。
- **规模**：单个模型最多约一百万顶点／三角面，编译器会按单节点上限（`65535` 顶点、`21845` 三角面）自动拆分。32 位客户端可用内存约 2 GB（可在 64 位 Windows 上开启[4GB 大内存支持 (LAA)](client-resource-capacity.zh-CN.md) 扩展至 4 GB 虚拟地址空间），超大地图请先实测内存峰值。

## 3. 画面：把光照烘进贴图

客户端只显示基础色贴图，没有实时光照、法线贴图与高光，因此需要把阴影与明暗烘焙进贴图：

1. 为物件展开不重叠 UV（智能 UV 投影即可），大物件可按每像素约 `1–3` 厘米拆分贴图。
2. 主光和天空光的方向与颜色对齐 `map.json` 的 `terrain.lighting`。
3. 使用 Cycles 烘焙「漫射」（勾选直接、间接、颜色，色彩管理选「标准」）；阴影过黑时可叠加约 10% 纯颜色烘焙作为底光。
4. 将烘焙图接为基础色贴图并移除程序化材质后再导出。

注意事项：
- **法线必须朝外**：开启「面朝向」确认可见面均为蓝色（反法线会烘成黑面）。
- **草与植物**可用几十万面以内的实景几何体，叶面颜色与下方地面接近会更自然。
- **挡镜头淡化**：小物件默认挡镜头半透明，地面与宽于 30 米的模型保持不透明；可通过 `objects[].camera_fade` 单独控制，建议把场馆墙体、立柱拆成独立物件。

## 4. 地面与地形

机体行走在 `257×257` 地形高度场上（格距 = `half_extent × 2 / 256`，`8192` 时约 `64` 厘米）：

- **只用地形**：提供 `height.png`、地表图层贴图与遮罩。
- **模型做地面**（精细地板推荐）：在模型上写 `"ground": ["Floor", "Platform_A"]` 让编译器采样这些网格上表面高度到地形格点，并设 `"terrain": {"render": false, ...}` 隐藏高度场只显示模型。

要点：
- **`height.png`**：`257×257` 灰度 PNG（8/16 位，黑=`min`，白=`max`），**第 0 行是北边（Blender `+Y`）、第 0 列是西边**（图层遮罩同方向）。可在 Blender 用高度图置换平面核对是否上下颠倒。
- **`ground`**：只选可站立表面（地板、高台、草坪、阶梯等，避免选入墙体与屋顶；比格距更细的台阶无法体现）。
- **碰撞**：`collision: "auto"` 为每个网格生成包围盒（适合箱子、柱子，切勿对整座场馆用 `auto`，场馆请用 `"none"` 并为墙体障碍单独配碰撞盒），或自定义 1–64 个碰撞盒（`center`、`half_extents`、`rotation_y`）。

## 5. 出生点、道具点、传送台

- `spawns.team_a`、`spawns.team_b` 各 6 个点，`spawns.shared` 为 1–12 个点（开放 `grid` 模式另需 `grid_respawn_a`/`grid_respawn_b`）；每个点含 `position` 与 `facing`（`[0, 1]` 朝北）。
- 出生点放在可见地面上方约 `200`（2 米，至少高出地面 `20` 且不在带碰撞物件内部）；调整 `ground` 后记得同步重摆出生点高度。
- `item_patterns`：`red` 与 `blue` 组数相同（每组 8 个点，最多 8 组；不需要时两边设空列表），不可低于地面 `5` 以上或在物件内。
- `launch_pads`：入口中心 `position`（地面上方约 `100`）、落点 `target`（活动区内、高于地面至少 `20`、低于 `ceiling`）、可选 `size`（`50–1000`，默认 `300`）与 `speed`（`16–100`，默认 `40`），直线飞行 `157–27081` 且无遮挡；传送台本身不可见，可同位放一个 `collision: "none"` 的外观模型。

## 6. 天空、雾和音乐

- `terrain.sky`（`zenith`、`horizon`、`ground`）与 `terrain.fog`（`color`、`start`、`end`，`end > start`）。
- `terrain.lighting`：`sun_direction` 必须朝下（`y < 0`）并与贴图烘焙方向一致。
- `presentation.bgm`：包内 MP3 或 `{"native": "BGM\\NNNN.mp3"}`。

## 7. 图标、名称和小地图

- **名称**：`name.zh` 与 `name.en`（最多 48 字符），`name.en` 会大写渲染在选图图标上方名牌上，建议不超过 16 个字符。
- **图标（`presentation.preview`）**：提供纯**场景图**（建议横图、宽不少于 `480` 像素、不要自带文字），编译器自动裁为 `120×64` 并添加发光英文名牌。
- **小地图（`presentation.minimap`）**：正方形 PNG，覆盖**整个地形**（边长 = `2 × half_extent`，北朝上、东朝右），编译器自动裁出活动区雷达图并加橙黄边框。
- `presentation.boundary_lines`（默认 `true`）在地形绘制活动区边界（地形隐藏时同步隐藏）。

## 8. `map.json` 骨架

`files` 须列出包内除 `map.json` 以外每个文件的 SHA-256：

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

## 9. 打包与交付

- 目录结构：`map.json`、`models/`（glTF 与贴图）、`terrain/`（高度图、图层与遮罩）、`images/`（场景图、小地图）。
- 每次改动文件后重新计算 `files` 的 SHA-256。
- 把完整文件夹（或压缩包）交给服主，由服主在 Manager「地图与任务导入」中登记、编译、安装客户端包、检查并应用服务端，随后重启 World/Battle 服务。

## 10. 交付前检查清单

- [ ] Blender 的 `+Y` 是北；已应用全部变换；`map.json` 中 `scale` 为 `100`。
- [ ] `height.png` 与遮罩第 0 行为北边，并对照模型检查方向。
- [ ] 可见面法线全部朝外（「面朝向」呈蓝色），无反法线。
- [ ] 光照与阴影已烘进贴图，不依赖视口环境光。
- [ ] 所有可站立表面已写入 `ground`；出生点在最终地面上方约 `200`。
- [ ] `team_a`、`team_b` 各 6 个出生点；`item_patterns` 红蓝组数一致（或均为空）。
- [ ] 单文件不超过 `64 MiB`，整包不超过 `512 MiB`，贴图不超过 `2048` 像素。
- [ ] 无骨骼和动画；透明材质使用 `BLEND`。
- [ ] 整座场馆未使用 `collision: "auto"`。
- [ ] `preview` 为纯场景图；`minimap` 北朝上且覆盖完整地形。
- [ ] `files` 摘要与实际文件完全一致。

## 11. 常见问题

| 现象 | 原因与处理 |
| --- | --- |
| 人走到地板下面，石头从地板穿出 | `height.png` 上下颠倒，或可站立表面漏写进 `ground`。 |
| 游戏里部分面发黑 | 法线朝内导致烘焙受光反了，翻转法线后重新烘焙。 |
| 游戏里比 Blender 里暗或平 | 视口依赖了 HDRI 或强环境光；游戏只渲染烘焙到基础色贴图里的明暗。 |
| 贴近边缘时整座场馆变半透明 | 把墙体与立柱拆成独立物件或给场馆设置 `"camera_fade": false`，并用最新配套 Manager 重新编译。 |
| 高面数模型进图崩溃 | 使用配套 Manager 重新编译（自动拆分为 `65535` 顶点／`21845` 三角面节点），并核对客户端内存与 LAA。 |
| 选图图标上缺少英文名 | 使用配套 Manager 重新编译（自动根据 `name.en` 渲染名牌）。 |
| 登记时提示「文件超过 64 MiB」 | 改用「glTF 分离」导出或将大模型拆分成多个物件。 |
| 出生点报错「低于地面」 | 修改 `ground` 后未同步抬高出生点，按新地面上方约 `200` 重新摆放。 |

路灯和发光表面的制作方法见[地图光源](map-import.zh-CN.md#地图光源)。
