# 副官分享包与能力扩展协议

[English](operator-pack-protocol.md) · [副官功能说明](operator-assistant.zh-CN.md)

`sdgo.operator-pack` version 1（通常保存为 `.opack`）用于在服主之间交换副官客户端资源、能力草稿、获取规则与商城预填。包内数据不会自行执行，也不会直接修改服务端或商城。

副官语音、图像等资源始终属于 **client-content**：只能随服主提供的客户端包或更新交付，绝不打包进 SDGO Mod Manager EXE、公开框架 Release、源码仓库或通用服务端包。

## 从零组合一个非敏感分享包

虚构案例“训练副官”仅使用作者自绘的 `training.png`（1–2048 像素），台词与语音显式沿用目标模板（`native_fallback`），能力设为常规 GP 加成 5%、无掉落（`60001` 为示例模板编号，须在目标客户端／服务端存在；新副官编号由 Manager 分配）：

```python
from pathlib import Path
from manager.engines.operators.assets import validate_png, sprite_binary
from manager.engines.operators.legacy_pack import package

image = Path("training.png").read_bytes()
width, height = validate_png(image)
files = {
    "txrs/9001.txr": image,
    "sprs/9001.spr": sprite_binary("txrs/9001.txr", width, height),
}
abilities = {
    "schema_version": 1, "mode": "custom",
    "general": {"gp_percent": 5, "unit_exp_percent": 0, "energy_save_percent": 0},
    "victory": {"gp_percent": 0, "unit_exp_percent": 0, "energy_save_percent": 0},
    "defeat": {"gp_percent": 0, "unit_exp_percent": 0, "energy_save_percent": 0},
    "timed": [], "pilot_exp_percent": 0, "mission_parts": None, "extensions": {},
}
raw = package(
    files,
    {"dialogue": "", "sprites": ["sprs/9001.spr"] * 7, "intro_voice": ""},
    pack_id="example.training.operator", name="训练副官", source_template=60001,
    resources_metadata={"voice_policy": "native_fallback"},
    abilities=abilities,
    acquisition={"delivery": "product", "drops": []},
    storefront={"name": "训练副官", "label": "永久副官", "price": 1000,
                "currency": "GB", "validity": 1},
)
with Path("training-operator.opack").open("xb") as output:
    output.write(raw)
```

如需同时替换语音，另提供台词 GDT、出击 ZSD 及各台词引用的 ZSD 并设置 `"voice_policy": "provided_only"`。

1. 在「副官与能力」配置好客户端与服务端目录，点击**「导入副官分享包」**预览 `training-operator.opack`，确认后点击**「创建独立副官草稿」**（API 调用方将 `import-preview` 返回的 `pack_sha256` 作为 `import` 的 `sha256`，勿传原 ZIP 摘要）。
2. 点击**「保存配置草稿」**，随后分别执行**「应用到服务端」**与**「生成客户端更新包」**／**「一键写入上方本机客户端（免手动导包）」**（`.opack` 用于作者交换，并非「导入功能扩展包」接受的运行包）。
3. 若设为商品销售，在「商城商品」→「副官商品草稿」创建未上架草稿，复核后再「应用到游戏」。

## 四个协议层

| 层 | version 1 的作用 | 导入后的状态 |
|---|---|---|
| `resources` | 台词表、七个图像角色、出击语音和完整依赖 | 编译到新副官自己的客户端命名空间 |
| `abilities` | 原生数值能力、任务部件、驾驶员经验及命名空间扩展 payload | 保存为能力草稿；服务端与运行时另行应用 |
| `acquisition` | `all_players`/`product` 登记和互斥掉落规则 | 保存到副官目录；服务端另行应用 |
| `storefront` | 商品名称、标签、价格、币种和期限预填 | 仅供商城模块创建未上架草稿 |

`layers` 必须精确等于 `{"resources": 1, "abilities": 1, "acquisition": 1, "storefront": 1}`，`required_features` 必须为 `[]`。

## ZIP 结构与完整 `operator-pack.json` 示例

ZIP 根目录为 `operator-pack.json`，原生资源仅接受 `gdrs/<数字>.gdt`、`sprs/<数字>.spr`、`txrs/<数字>.txr` 与 `sdrs/<数字>.zsd`（忽略大小写；限制：压缩包 `128 MiB`、解压总量 `256 MiB`、单文件 `64 MiB`、最多 `4096` 条目；拒绝符号链接、路径越界与加密条目，忽略非资源文件且永不执行）。`pack_id` 须匹配 `[a-z0-9][a-z0-9_.-]{0,95}`，`name` 为 `1–48` 个 UTF-16 字符，`distribution` 必须为 `{"scope": "client-content", "bundle_with_manager": false}`。

将 `<...>` 替换为真实字节数整数与 64 位小写 SHA-256 摘要后方可验证：

```json
{
  "format": "sdgo.operator-pack",
  "format_version": 1,
  "pack_id": "example.operator",
  "name": "自定义副官",
  "layers": {
    "resources": 1,
    "abilities": 1,
    "acquisition": 1,
    "storefront": 1
  },
  "required_features": [],
  "source_template": 60001,
  "distribution": {
    "scope": "client-content",
    "bundle_with_manager": false
  },
  "resources": {
    "profile": {
      "dialogue": "gdrs/1.gdt",
      "sprites": [
        "sprs/1.spr",
        "sprs/1.spr",
        "sprs/1.spr",
        "sprs/1.spr",
        "sprs/1.spr",
        "sprs/1.spr",
        "sprs/1.spr"
      ],
      "intro_voice": "sdrs/1.zsd"
    },
    "locale": "zh-HK",
    "voice_policy": "provided_only"
  },
  "files": {
    "gdrs/1.gdt": {"bytes": "<真实整数>", "sha256": "<64 位小写十六进制>"},
    "sprs/1.spr": {"bytes": "<真实整数>", "sha256": "<64 位小写十六进制>"},
    "txrs/1.txr": {"bytes": "<真实整数>", "sha256": "<64 位小写十六进制>"},
    "sdrs/1.zsd": {"bytes": "<真实整数>", "sha256": "<64 位小写十六进制>"}
  },
  "abilities": {
    "schema_version": 1,
    "mode": "inherit",
    "general": {"gp_percent": 0, "unit_exp_percent": 0, "energy_save_percent": 0},
    "victory": {"gp_percent": 0, "unit_exp_percent": 0, "energy_save_percent": 0},
    "defeat": {"gp_percent": 0, "unit_exp_percent": 0, "energy_save_percent": 0},
    "timed": [],
    "pilot_exp_percent": 0,
    "mission_parts": null,
    "extensions": {}
  },
  "acquisition": {
    "delivery": "product",
    "drops": []
  },
  "storefront": {
    "name": "自定义副官",
    "label": "永久副官",
    "price": 1000,
    "currency": "GB",
    "validity": 1
  }
}
```

## 资源层（`resources`）

- `resources.profile` 精确包含 `dialogue`（710 字节台词表）、7 个 `sprites` 槽位与 `intro_voice`（空字符串从 `source_template` 回退；技能／动作由 `template_id` 独立指定）。
- **SPR 与 TXR**：支持 SPR version `10000`/`11000`、kind `20`、`1–1024` 帧；纹理引用为独立 32-wchar 字段（最多 31 个 UTF-16 单元加 NUL）。编译后生成逐副官 `resources.zdx`/`resources.zpk` 与 `resource-overlay.ini`，纹理使用受限别名 `sdgo/optex/<operator_id>/<numeric_index>.txr` 由共享资源代理挂载。
- **台词（710 字节）与语音**：`+0` 为 50 wchar `event`，`+100` 为 200 wchar 字幕，`+502` 与 `+602` 为两个 50 wchar 语音引用（ZSD 保留原生 MP3/WAVE/MPEG 流）。`voice_policy` 可选 `provided_only`（带 `locale` 时默认，清空未打包语音引用）或 `native_fallback`（沿用目标客户端原生语音）。

## 能力、获取与商城层

省略 `abilities` 或传 `null` 表示继承模板。显式 `abilities` 对象必须包含全部九个字段（`schema_version`、`mode` [`inherit`/`custom`]、`general`、`victory`、`defeat`、`timed`、`pilot_exp_percent`、`mission_parts`、`extensions`）：

```json
{
  "schema_version": 1,
  "mode": "custom",
  "general": {"gp_percent": 10, "unit_exp_percent": 0, "energy_save_percent": 0},
  "victory": {"gp_percent": 20, "unit_exp_percent": 10, "energy_save_percent": 0},
  "defeat": {"gp_percent": 0, "unit_exp_percent": 5, "energy_save_percent": 0},
  "timed": [
    {"start": "18:00", "end": "22:00", "gp_percent": 20, "unit_exp_percent": 20, "energy_save_percent": 0}
  ],
  "pilot_exp_percent": 10,
  "mission_parts": true,
  "extensions": {}
}
```

- `gp_percent`、`unit_exp_percent`、`energy_save_percent` 为 `0–100` 整数（拒绝布尔值），编译至 `BattleResult`/`TeamWin`/`TeamLose` 的 `PointAdd`/`UnitExpAdd`/`EnergySave`；`pilot_exp_percent` 由 BattleServer 运行组件独立结算。
- `timed` 最多 4 项按 `start` 升序（`HH:MM`、闭区间、不可跨午夜，重叠时 `AddOn1..AddOn4` 命中首项）。`mission_parts` 为 `null`、`true` 或 `false`。
- `acquisition`：`delivery` 为 `all_players` 或 `product`；`drops` 每条包含 `category_id`、`chance_bps`（`0–10000`，合计不超过 `10000`）、`min_amount`/`max_amount`（`1–65535`）与可选 `pool`。
- `storefront`：可选 `name`、`label`、正整数 `price`、`currency`（`GB`/`MB`）与正整数 `validity`，仅供商城创建未上架草稿时预填。

## 技术细节

### 命名空间扩展 SDK 与 ABI

`abilities.extensions` 将 `[a-z][a-z0-9_.-]{0,63}` 命名空间（须先在 `catalog.registered_ability_extensions` 登记且服务端已加载对应受信任原生处理器）映射到有限 JSON payload（解码后 `ExtensionsHex` 最大 `16384` 字节）。任一处理器缺失时整套能力返回 `NO_CHANGE`。ABI 定义见 [`include/sdgo/operator_effects.h`](../include/sdgo/operator_effects.h)（`SdgoOperatorEffectsRegisterExtensionHandlerV1`、`cdecl` 登记 / `stdcall` 回调，可写目标为驾驶员经验、机体经验、GP）与 [`include/sdgo/operator_reward_filter.h`](../include/sdgo/operator_reward_filter.h)。

### Manager API（`/api/providers/operators`）

| 方法 | 路由 | 作用 |
|---|---|---|
| `GET` | `/api/operators/protocol` | 读取协议、示例与 SDK 边界 |
| `GET` | `/api/operators` | 读取目录、revision、扩展登记与已导入包 |
| `POST` | `/api/operators/import-preview` | 规范化并缓存包（`{"zip","filename"}` 或 `{"path"}`），返回 `pack_sha256` |
| `POST` | `/api/operators/import` | 创建独立副官草稿（`{"sha256","name","template_id","source_template"}`） |
| `GET` | `/api/operators/packs/{sha256}/portrait` | 读取包头像预览 |
| `GET` | `/api/operators/{id}/share` | 导出当前包来源副官为 `.opack` |
| `PUT` | `/api/operators/{id}` | 保存副官配置草稿（须携带 `X-Catalog-Revision`） |

### 生效状态链

各阶段相互独立：(1) `.opack` 预览校验 → (2) 草稿已保存 → (3) 服务端目录与能力行已应用 → (4) 客户端资源包已安装 → (5) BattleServer 能力文件已安装 → (6) BattleServer 重启并载入配置 → (7) 实时状态核对 PID、版本、revision、已载入 profile 数与 hook 模式一致。
