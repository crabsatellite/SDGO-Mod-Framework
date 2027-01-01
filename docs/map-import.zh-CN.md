# 地图与任务导入

[English](map-import.md) · [返回功能目录](../README.zh-CN.md) · [大体积地图包与 4GB 大内存支持 (LAA)](client-resource-capacity.zh-CN.md)

把在游戏外按**地图包协议**制作好的地图和 PvE 任务登记到游戏里：包含地形、物件、出生点、天空、小地图、音乐，以及带阶段目标、刷怪、人物对话、开场／过场／终场动画和原生机体图片横幅的任务。导入后的地图出现在对战房间选图列表，任务出现在任务列表，与原有地图、任务并存。

制作对战地图请先看[对战地图制作指南](map-pvp-authoring.zh-CN.md)（尺寸、Blender 导出、烘焙光照、地面、出生点、图标与交付检查清单）。本功能只负责导入，不会拆解、导出或改写游戏原有的地图与任务。

![原生机体图片横幅](map-native-cutin-demo.webp)

*（此处使用游戏自带素材演示原生入场与退出动画；各任务实际使用的图片由服主内容包提供。）*

| 组成 | 作用 |
| --- | --- |
| Manager「地图与任务导入」面板 | 登记地图包、调整名称／模式／服务器、编译、安装客户端包、检查并应用服务端 |
| 客户端 Mod `map_catalog` | 启动时登记导入的地图行与任务记录，提供地形／模型／贴图覆盖资源，加载任务过场与阶段脚本，启用任务人物对话 |
| BattleServer Mod `map_catalog_server` | 按内容包声明应用阶段衔接与非致命边界反馈；校验任务、阶段、真实参与者和冷却后同步 HP |

## 4 步快速上手（使用内置「双谷要塞 · 奥德萨作战」示例）

Manager 已内置并校验《双谷要塞 · 奥德萨作战》的完整公开源码——包含 8 阶段 PvE 任务、四档难度、要塞闸门护罩、队伍行进过场、友军撤离与原生机体横幅（源码同样位于 [`examples/maps/twin-valley-fortress`](../examples/maps/twin-valley-fortress)，可先看 [`OPEN-ME.md`](../examples/maps/twin-valley-fortress/OPEN-ME.md) 与 [`CREDITS.md`](../examples/maps/twin-valley-fortress/CREDITS.md)）。

![Manager 中查看 OPEN 默认任务源码](map-open-source-demo.webp)

1. **配置目录与位置**：打开 Manager 左侧的「地图与任务导入」，展开顶部「第一步：设置配置文件与游戏／服务器路径」（已配置时显示为「工作目录与配置文件路径（点此修改）」），填写「地图工作区目录（留空使用 Manager 数据目录）」、「配套客户端目录（编译基准与安装目标）」与「WorldServer INI（留空只生成离线发布物）」，点击**「保存位置设置」**。
2. **登记内置示例**：在**「内置示例地图与任务」**卡片中可浏览源码树与文件内容（浏览不会修改数据库），点击**「加入示例到工作区」**将其复制到可编辑工作区。
3. **编译并安装客户端包**：在**「编译与发布」**点击**「编译全部启用的地图」**；先关闭目标游戏客户端，再点击**「安装客户端包」**（也可点击**「下载客户端包」**导出 `SDGO-MapImport-Client.zip` 分发给玩家）。
4. **应用到服务端并重启**：点击**「检查服务端（不写入）」**核对将新增／更新的行并确认无冲突，点击**「应用到服务端」**和**「核对服务端数据」**，最后**重启 WorldServer、BattleServer 与客户端**即可体验。

## 日常 Manager 工作流

- **登记自定义地图目录**：在「登记地图包」输入包含 `map.json` 的目录路径并点击**「登记」**。同一 `map_key` 重复登记会更新文件并保留已改过的名称与设置。
- **编辑已登记地图**：在「已登记的地图」修改「中文名称」「英文名称」「发布这张地图」「对战模式」「开放服务器」「任务」勾选后点**「保存」**（或用「上移」「移除」调整顺序）。
- **「编译与发布」7 个按钮说明**：
  - **「编译全部启用的地图」**：按登记顺序紧接原生地图／任务之后自动连续编号并编译（调整顺序或移除会让后面的地图重新编号）。
  - **「安装客户端包」**：把当前编译包安装到已配置的客户端（需先关闭游戏）。
  - **「检查服务端（不写入）」**：只读预览 SQL 新增／更新与冲突（绝不覆盖非地图导入写入的原有数据）。
  - **「应用到服务端」**：在一个事务内写入地图与任务行（并把声明立即衔接的任务名单写入已装 `map_catalog_server` 的 BattleServer）。
  - **「核对服务端数据」**：核对数据库当前行与发布物是否一致。
  - **「从磁盘安装地图 ZIP」**：直接从磁盘选取已有 `SDGO-MapImport-Client.zip` 分块安装（支持大于 128 MiB 的多段大包，需先关闭客户端）。
  - **「下载客户端包」**：下载 `SDGO-MapImport-Client.zip` 供玩家端分发。

## 不依赖现成地图素材的最小案例

先做虚构的“训练场”（平地、一层纯色地表、两队各六个出生点，无模型和任务）。下方脚本需要 Pillow，也可以用任何图像工具按相同尺寸保存 PNG：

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

再加一个虚构“30 秒演习”任务时，将下面内容保存为 `missions/drill.json`（把示例 `500` 换成客户端与服务端确实存在的 NPC 模板），并在 `map.json.files` 补充它的 SHA-256（`files` 不列出 `map.json` 自身）：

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

确认 `BGM\0001.mp3` 在目标客户端存在（或改用包内自带 MP3），随后在 Manager 重新登记、编译、安装并应用两端。

## 常见问题排查

- **地图或任务缺失、旧名称未更新**：客户端 `map_catalog` 与服务端 `map_catalog_server` 必须使用同一套发布物；应用并安装后需重启 WorldServer、BattleServer 与客户端。
- **客户端日志定位**：在 `sdgo/logs/sdgo.log` 中查看 `map_catalog: native map rows registered`、`native mission records registered`、`imported resource loaded: trns\…`、`imported mission script call: …` 和 `imported cutscene finished: …`。若任务打不开或缺少单位，在 Mod 设置开启「写入游戏原生调试日志」后查看 `app_log` 中的缺失编号。
- **HDR 泛白或读取画面仍是随机图**：使用最新版 Manager 重新编译并安装客户端；若读取海报未显示，检查 `sdgo.log` 中的 `imported mission …: mission poster loading screen`，提示目录行不可达说明编号有缺口，重新编译安装整组即可。
- **「检查服务端（不写入）」报冲突**：目标库已有同编号的非导入数据，请确认客户端与服务端来自同一套基线数据。
- **超过 128 MiB 的大地图包**：需启用「64 位资源后台」并使用「从磁盘安装地图 ZIP」（详见[客户端资源容量](client-resource-capacity.zh-CN.md)）。

## 技术细节

### 地图包协议（`map.json`）

包内所有文件（`.glb`/`.gltf`、`.bin`、PNG/JPEG 贴图、MP3 音乐、`missions/*.json`）均须在 `files` 列出小写 SHA-256。坐标系与游戏世界一致（X 向东、Y 向上、Z 向北、原点在地形中心；`height.png` 第 0 行为北、第 0 列为西；glTF 右手系 -Z 朝前在编译时自动换算；`rotation_y` 为俯视顺时针角度，0 朝北、90 朝东）。贴图最大缩至 `2048` 像素（不透明转 JPEG，带透明保持无损）；客户端仅渲染漫反射基础色（环境光遮蔽与阴影需提前烘焙进贴图）。单个静态网格最多约一百万顶点／三角面，编译器按单节点上限（`65535` 顶点、`21845` 三角面）自动拆分。半透明材质使用 `alphaMode: "BLEND"`（保留 `baseColorFactor`、PNG 透明通道与可选 `doubleSided`）。

| 字段 | 说明 |
| --- | --- |
| `schema`、`schema_version` | `sdgo.map-package`，`1`～`4`（命名原生物件需 v2；`launch_pads`、`objects[].ground` 与 `terrain.render` 需 v3；`block.ruin` 与 `block.supports` 需 v4） |
| `map_key` | 唯一标识：`3..64` 个小写字母、数字、`.`、`_`、`-` |
| `name`、`description` | `{"zh": …, "en": …}`；名称最多 48 字符，中文说明最多 99 个 UTF-16 代码单元 |
| `modes`、`servers` | 对战模式（`normal`、`deathmatch`、`grid`、`tag`、`captain`、`ai`、`ai_battleship`；纯任务图可为空）与服务器类型（`training`、`beginner`、`expert`、`clan`） |
| `terrain` | `half_extent`（`4096`/`8192`/`16384`）、`height`（257×257 灰度 PNG、`min`/`max`）、`render`（v3，`false` 隐藏地形网格）、`layers`（1–8 层 `texture`/`mask`/`tiling`）、`lighting`（`sun_direction` `y < 0`、`sun_color`、`ambient`、`bake_shadows`）、`fog`、`sky`、`play_area`（`half_x`、`half_z`、`ceiling`） |
| `objects` | 最多 1024 个物件：`model` 或 `native_model`、`position`、`rotation_y`、`scale`、`collision`（`auto`、`none` 或碰撞盒列表）、可选 `only`（`pvp`/`mission`）；v2 增加 `id`、可破坏 `block`（`template`、`name`、可选 `hp`）、`initially_hidden`；v3 增加可行走 `ground`（`true` 或 1–64 个 glTF 节点名，按格距 `half_extent * 2 / 256` 采样到地形格点）与 `camera_fade`；v4 为 `block` 增加 `ruin` 与 `supports`，见[可破坏建筑](#可破坏建筑) |
| `spawns`、`sectors`、`item_patterns` | `team_a`/`team_b` 各 6 点、`shared` 1–12 点（第 *p* 阶段复活对应 `shared[2p-2]`/`shared[2p-1]`、区域 `warp` 点或 `enter.area`）、`grid_respawn_a`/`b`、任务 `sectors`、对称的 `red`/`blue` 道具组 |
| `launch_pads` | v3：最多 64 个传送台（入口中心 `position`、落点 `target` 需在活动区且高于地面至少 20、低于 `ceiling`，`size` 50..1000 默认 300，`speed` 16..100 默认 40，无遮挡飞行距离 157..27081） |
| `presentation`、`files` | `preview`（裁成 120×64 配上方 19 行发光英文像素名牌）、`minimap`、`bgm`、`boundary_lines`（默认 `true`），以及 `files` SHA-256 清单 |

### 任务协议（`missions/*.json`）

![原生闸门开合](map-native-gate-demo.webp)

![原生触边网格与光圈](map-native-boundary-demo.webp)

![队伍沿原生路点通过基地闸门](map-party-walk-demo.webp)

| 字段 | 说明 |
| --- | --- |
| `schema`、`schema_version` | `sdgo.map-mission`，`1`～`5`（v2：横幅与 `transition_delay: "immediate"`；v3：`block_attack` 与 `enter.blocks`；v4：`section_clear`、`boundary_warning`、`boundary_damage`、`boundary_markings`；v5：`hp_by_difficulty`、`damage_gates`、`retreat_allies`、`party` 行进过场） |
| `mission_key`、`name`、`description` | 任务标识、名称（`name.zh` 保留至目录／房名／目标）与说明 |
| `transition_delay` | `native`（默认）或 `immediate`（跳过非终局阶段固定等待，保留完整过场与终局结算） |
| `briefing.zh`、`difficulties`、`bgm` | 最多 5 行、每行 49 字；1–4 档难度（`level`、`required_rank`、`time_limit`、`lives`）；任务音乐 |
| `npcs`、`lines` | `template` 或 `unit`+`base`、`hp`、`hp_by_difficulty`（v5）、`boss`、`name`、`ai`、`label`、`attack`/`special_attack`（0.25–4）、`cutin`（`native_sprite` 或 `image`+`crop` 配 `line`）、`block_attack`（v3，与 `ai` 互斥）；`lines`（`portrait`、`speaker`、`text`） |
| `banners`、`presentation` | `banners`（512×128 PNG）；可选 `list_banner`（155×68）、`room_icon`（120×83）、`room_poster`（250×120）、`title`（155×22）、`loading`（1024×1024）与 `loading_screen`（`poster`/`random`） |
| `area`、`boundary_*` | 开局活动范围 `[左 x, 上 z, 右 x, 下 z]`（需配合 `opening` 过场）；v4 `boundary_warning`（12 秒冷却）、`boundary_damage`（非致命 `permille` 1..999、`cooldown` 0.25..60 秒）、`boundary_markings`（`all`/`initial`） |
| `drops`、`sectors` | 可选通关掉落（`normal`、`blueprints`、`blueprint_per_mille` 1–50 合计上限 500）；`sectors`（`warp` 1–8 点、`facing`、`rect`） |
| `cutscenes`、`opening`、`ending` | `length`（1–60 秒）、`actors`（`npc`、`at`、`facing`、`hold`、`side`）、`camera`（`pos`/`look`）、`events`（`anim`、`move_to`、`banner`、`line`、`effect`、`sound`、`shake`）、v5 `party`（`from`/`via`/`to` 对应 `enter.sector.warp`，`include_wingmen`） |
| `phases` | 1–8 阶段：`key`、`objective`、`section_clear`（v4）、`goal`（`kill`、`kill_any`、`survive`）、`fail`（`time_limit`、`lose`）、`spawns`（`at`、`every`、`side`、`min_free`）、`slots`（`ally + enemy <= 10`）、`enter`（`cutscene`、`lines`、`sector`、`area`、`blocks`、`boundary_warning`）、`reward`、`next`、v5 `damage_gates` 与 `retreat_allies` |

服务端计划使用 `sdgo.map-import-server-plan/4`（旧版 v1–v3 仍可读）；GameTest 用例 `mission.import_flow` 可在日志输出 `imported mission local area ...` 以核对活动范围。

## 地图环境

地图包可以在 `terrain.environment` 中提供默认环境。省略时沿用自动识别。下面的片段放在已有的 `terrain` 对象中。环境定义随客户端地图发布，玩家和服主仍可覆盖。自定义全景图由 Manager 管理，不接受地图包提供的本地路径。

```json
{
  "environment": {
    "kind": "outdoor", "sky": "dynamic", "hour": "dusk",
    "weather": "rain", "dynamic": "on", "interval": 150, "chance": 35
  }
}
```

可用类型

| 字段 | 可用值 |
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

## 可破坏建筑

带 `block` 的物件有独立 HP，血量由服务端判定，中途加入的玩家会看到已被摧毁的状态。`schema_version` 设为 `4` 后，可以再声明两项：

- `ruin`：摧毁后留在原地的模型，可以是包内 `.glb`／`.gltf`，也可以是 `mdrs\NNNN.mod` 形式的客户端模型。废墟保留碰撞。不填则原地清空，道路随之打开。
- `supports`：最多 3 个物件 `id`。本物件被摧毁时，它们跟着一起被摧毁，并可以继续带动各自支撑的物件。关系不能形成循环。

把一座塔分成几段，各段声明自己撑着哪一段，打断底座就会整座倒下，只打掉塔顶则下面仍然站立：

```json
[
  {"id": "tower_base", "model": "models/tower-base.glb", "position": [0, 0, 0],
   "block": {"template": 80325, "name": {"zh": "塔楼底座", "en": "Tower base"}, "hp": 9000,
             "ruin": "models/tower-ruin.glb", "supports": ["tower_top"]}},
  {"id": "tower_top", "model": "models/tower-top.glb", "position": [0, 400, 0],
   "block": {"template": 80325, "name": {"zh": "塔楼顶层", "en": "Tower top"}, "hp": 5000}}
]
```

`template` 是客户端和服务端都已有的可破坏物件编号，决定命中特效、爆炸特效、声音和镜头震动。玩家开启[建筑倒塌](native-display.zh-CN.md#精细材质机体战损与建筑倒塌)后，任何可破坏物件都会自动碎裂落下，无需为它准备碎块模型。v2 与 v3 的地图包按原样编译。

## 地图光源

![双谷要塞路灯重新编译前后](map-lamp-emission.webp)

已有地图包可以保持原样。路灯、信号灯和能量核心可以按用途声明光源。

- 在 `terrain.lighting.lights` 中放置最多 7 盏点光源，给太阳预留一路。使用 Y 轴向上的地图坐标，RGB 强度每通道 0–4，至少一个通道非零，半径为 1–32768 个地图单位。编译后会写入原生 TRN 灯光并烘焙到地形。
- 只需要模型表面发光时，在 glTF 材质中写入 `emissiveFactor`（RGB，每通道 0–1）。若要在附近地面留下光斑，可在材质的 `extras` 中写入正数 `sdgoLightRadius`，最大 32768 个地图单位。编译器按每个发光网格的包围盒中心、实例缩放和朝向烘焙，每张图最多 256 处。可破坏的任务物件不会留下永久光斑。双谷要塞的 16 盏路灯共用一份模型标注。
- 开启高画质光影后，小型静态发光网格还会在附近机体上形成局部反光，范围按模型实际大小估算。需要精确的照明半径时请声明点光源。已有灯具无需重新导入，地面烘焙仍由 `sdgoLightRadius` 控制。
- 编译报告列出 `point_lights` 和 `baked_emitters`。在原有 `terrain.lighting` 中加入以下 `lights` 数组即可放置点光源。

```json
{
  "lights": [
    {"position": [0, 160, 0], "color": [1, 0.65, 0.26], "radius": 800}
  ]
}
```

导入器在线性颜色空间合成原生底色与发光色，深色底图上的灯罩也能发光。保留贴图透明度和源文件。
